#pragma once

#include <memory>
#include <queue>
#include <string>
#include <vector>

#include "GridTile.h"
#include "ankerl/unordered_dense.h"
#include "v2d.h"

namespace ElecSim {
#ifdef SIM_PREPROCESSING
// This class (at least in the future) contains all tiles and tilegroups,
// returning a shared pointer to a special SimObject that will only have one
// available function - ProcessSignal.

class SimulationObject {
 public:
  virtual ~SimulationObject() = default;
  // Called when a signal arrives at this object while the simulation runs.
  // Updates tile states, marks every tile it touched as affected and emits
  // the resulting signals, all through the tick context.
  virtual void ProcessSignal(const SignalEvent& signal, TickContext& ctx) = 0;
  virtual std::string GetObjectInfo() const = 0;
};

class TileGroupManager {
 private:
  // This is a map of all tiles, keyed by their position.
  // The value is a shared pointer to the tile.
  using TileMap = ankerl::unordered_dense::map<vi2d, std::shared_ptr<GridTile>,
                                               PositionHash>;

  class SimulationTile : public SimulationObject {
   public:
    std::shared_ptr<GridTile> tile;
    // receivers[dir] is the neighbour in that direction if it accepts input
    // from this tile, nullptr otherwise. Resolved once here so the hot path
    // never looks tiles up by position.
    std::array<GridTile*, static_cast<int>(Direction::Count)> receivers{};

    SimulationTile(std::shared_ptr<GridTile> t, const TileMap& tiles);
    std::string GetObjectInfo() const final {
      std::string info = "SimulationTile:\n  ";
      info += tile->GetTileInformation();
      return info;
    }
    void ProcessSignal(const SignalEvent& signal, TickContext& ctx) final {
      auto newSignals = tile->ProcessSignal(signal);
      ctx.MarkAffected(tile.get());
      // Tiles always emit from their own position, so the target is simply
      // the neighbour on the side the signal leaves through.
      for (const auto& newSignal : newSignals) {
        const auto outDir = FlipDirection(newSignal.fromDirection);
        if (auto* target = receivers[static_cast<std::size_t>(outDir)]) {
          ctx.Emit(target, newSignal);
        }
      }
    }
  };

  class SimulationGroup : public SimulationObject {
   public:
    struct OutputTile {
      std::shared_ptr<GridTile> tile;
      std::shared_ptr<GridTile> inputterTile;
    };

   private:
    // Precomputed per output, so a pulse through the group needs no lookups.
    struct ResolvedOutput {
      GridTile* target;
      GridTile* inputter;
      vi2d inputterPos;
      Direction direction;  // From the inputter to the target.
      bool accepts;         // Whether the target can receive from that side.
    };

    // The shared_ptrs keep the tiles alive; the raw copies are what the hot
    // path iterates.
    std::shared_ptr<GridTile> inputTile;
    std::vector<std::shared_ptr<GridTile>> inbetweenTiles;
    std::vector<OutputTile> outputTiles;
    std::vector<GridTile*> inbetween;
    std::vector<ResolvedOutput> outputs;

   public:
    explicit SimulationGroup(std::shared_ptr<GridTile> input,
                             std::vector<std::shared_ptr<GridTile>> pathTiles,
                             std::vector<OutputTile> outputList);
    std::string GetObjectInfo() const final;
    void ProcessSignal(const SignalEvent& signal, TickContext& ctx) final;
  };

 private:
  using SimObjMap =
      ankerl::unordered_dense::map<vi2d, std::shared_ptr<SimulationObject>,
                                   PositionHash>;
  SimObjMap simulationObjects;

  // Helper functions for preprocessing
  bool HasOutputConnection(const std::shared_ptr<GridTile>& tile,
                           const TileMap& tiles) const;
  bool HasDeterministicInputs(const std::shared_ptr<GridTile>& tile,
                              const TileMap& tiles) const;
  bool IsValidStartTile(const std::shared_ptr<GridTile>& tile,
                        const TileMap& tiles) const;
  std::vector<std::shared_ptr<GridTile>> FindInitialStartTiles(
      const TileMap& tiles) const;
  int CountInputsToTile(const std::shared_ptr<GridTile>& neighbor,
                        const TileMap& tiles) const;
  std::shared_ptr<GridTile> FindInputterTile(
      const std::shared_ptr<GridTile>& tile, const TileMap& tiles,
      const ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>&
          pathVisited) const;
  void QueueNeighborsAsStartTiles(
      const std::shared_ptr<GridTile>& tile, const TileMap& tiles,
      std::queue<std::shared_ptr<GridTile>>& pendingStartTiles,
      const ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>&
          globalVisited) const;
  void ProcessDeterministicTileNeighbors(
      const std::shared_ptr<GridTile>& current, const TileMap& tiles,
      std::queue<std::shared_ptr<GridTile>>& pathQueue,
      std::vector<SimulationGroup::OutputTile>& outputTiles,
      std::queue<std::shared_ptr<GridTile>>& pendingStartTiles,
      const ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>&
          globalVisited) const;

  struct PathTraceResult {
    std::vector<std::shared_ptr<GridTile>> pathTiles;
    std::vector<SimulationGroup::OutputTile> outputTiles;
    ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>
        pathVisited;
  };

  PathTraceResult TraceDeterministicPath(
      const std::shared_ptr<GridTile>& inputTile, const TileMap& tiles,
      std::queue<std::shared_ptr<GridTile>>& pendingStartTiles,
      const ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>&
          globalVisited) const;
  void CreateSimulationObject(
      const std::shared_ptr<GridTile>& inputTile, const TileMap& tiles,
      std::vector<std::shared_ptr<GridTile>> pathTiles,
      std::vector<SimulationGroup::OutputTile> outputTiles);
  void CoverRemainingTiles(
      const TileMap& tiles,
      ankerl::unordered_dense::segmented_set<std::shared_ptr<GridTile>>&
          globalVisited);

 public:
  TileGroupManager() = default;
  void Clear() { simulationObjects.clear(); }
  void PreprocessTiles(const TileMap& tiles);  // This will preprocess all tiles
                                               // and create simulation objects.
  ~TileGroupManager() = default;
};

#endif  // SIM_PREPROCESSING

}  // namespace ElecSim
