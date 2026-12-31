# PySysLinkBase

Simulation engine of [PySysLink](https://github.com/PySysLink), an open source framework for the simulation of dynamic systems with block diagrams. It is written in C++, and it simulates a list of blocks and links, that are created by its plugins.

**To use PySysLink, do not install this repository alone, as it does not have any block.** The packages of [PySysLinkBaseBundle](https://github.com/PySysLink/PySysLinkBaseBundle) have the engine with all its plugins, as described in the [installation](https://pysyslink.readthedocs.io/en/latest/installation.html).

This page is for the developers of the engine. [Architecture](https://pysyslink.readthedocs.io/en/latest/architecture.html) describes how it works, [Creating blocks](https://pysyslink.readthedocs.io/en/latest/creating_blocks.html) how to write a plugin, and the [C++ API](https://pysyslink.readthedocs.io/en/latest/api/library_root.html) has all the classes.

## Building and testing

The dependencies are in the README of [PySysLinkBaseBundle](https://github.com/PySysLink/PySysLinkBaseBundle#building-from-the-sources), which also builds the engine together with its plugins. To build only the engine:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

The tests use GoogleTest, that is downloaded by CMake. These are the options:

| Option | |
|---|---|
| `-DBUILD_TESTING=OFF` | Do not build the tests |
| `-DBUILD_EXAMPLES=ON` | Build the programs of `Examples` |
| `-DPYSYSLINK_LOGGING=OFF` | Do not include the log messages. The plugins that are built with this package follow the option, and spdlog and fmt are not needed. The errors that stop the simulation are still shown |

## Main classes

| Class | Responsibility |
|---|---|
| `ModelParser` | Reads the YAML file of a model, and creates its blocks and links |
| `BlockTypeSupportPluginLoader` | Loads the plugins |
| `IBlockFactory` | Interface of the plugins, that creates the blocks of a type |
| `ISimulationBlock` | Interface of the blocks |
| `ISimulationBlockWithContinuousStates` | Interface of the blocks whose states are integrated by a solver |
| `SimulationModel` | Blocks and links of a model. It propagates the sample times and sorts the blocks |
| `SimulationManager` | Runs the simulation: the discrete samples, the solvers and the results |
| `SampleTime` | Sample time of a block: constant, discrete, continuous, inherited... |
| `BasicOdeSolver`, `IOdeStepSolver`, `SolverFactory` | Integration of the continuous blocks, methods of integration, and their creation from the options |
| `SpdlogManager` | Level and topics of the log messages. It is the only part that uses spdlog |

The blocks with memory have to update it in `UpdateStates()`, that is called once in each instant, and not in `ComputeOutputsOfBlock()`, that can be called several times. The engine adds the name of the block to its errors, so the blocks do not need to do it.

## Log messages

To write messages, in the engine or in a plugin:

```cpp
#include <PySysLinkBase/Logging.h>

PSL_LOG_DEBUG("engine/solver", "Step with size {} rejected", step); // Also PSL_LOG_WARN and PSL_LOG_ERROR
```

The topic is the name of the component and the one of the part. The arguments are only evaluated if the message is shown. The options to choose the messages are in [Command line](https://pysyslink.readthedocs.io/en/latest/command_line.html).

## License

[GNU General Public License, version 3](LICENSE), with the [PySysLink Plugin Exception](PLUGIN_EXCEPTION.md): the plugins that
add blocks to PySysLink can have any license, also a proprietary one.
