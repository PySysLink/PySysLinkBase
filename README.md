# PySysLinkBase

**PySysLinkBase** is the core simulation engine for PySysLink – an open source, Simulink‑inspired tool for modeling and simulating block diagrams. It is designed to support both discrete and continuous dynamics while remaining flexible enough to be extended via plug‑ins. PySysLinkBase provides the essential interfaces and classes that allow users to define simulation models in YAML, execute simulations, and manage inter‑block communication.

## Installation

To build and install PySysLinkBase on your system, follow these steps:

1. **Clone the Repository:**

   ```bash
   git clone https://github.com/PySysLink/PySysLinkBase.git
   cd PySysLinkBase
   ```

2. **Create a Build Directory:**

   ```bash
   mkdir build
   cd build
   ```

3. **Configure the Project with CMake:**

   ```bash
   cmake ..
   ```

4. **Build the Project:**

   ```bash
   make
   ```

5. **Install the Library:**

   (Installation typically requires superuser privileges.)

   ```bash
   sudo make install
   ```

## Building and Running Tests

The tests use GoogleTest, which is downloaded when configuring, and run with CTest. They are built by default; add
`-DBUILD_TESTING=OFF` to skip them:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`-DBUILD_EXAMPLES=ON` also builds the programs in `Examples`.

## Log messages

The messages are written to the standard error, so they can be redirected with `2> log.txt`:

```
19:45:07.792 WARN  [engine/parsing] Block position (position) has nothing connected to the input port 0.
```

| Option | Messages |
|---|---|
| `--log-level silent` | None. The exit code tells if there was an error |
| `--log-level error` | The errors that stop the simulation |
| `--log-level warning` | Also the warnings. This is the default |
| `--verbose solver,plugin/fmu` | Also the debug messages of these topics |
| `--extra-verbose` | All |

`--list-log-topics` shows the topics. They can be given complete (`engine/solver`), only by their name (`solver`), or by
component (`engine`, `plugin`).

To write messages, in the engine or in a plug‑in:

```cpp
#include <PySysLinkBase/Logging.h>

PSL_LOG_DEBUG("plugin/my_plugin", "Step with size {} rejected", step); // Also PSL_LOG_WARN and PSL_LOG_ERROR
```

The arguments are only evaluated if the message is shown.

With the CMake option `-DPYSYSLINK_LOGGING=OFF` the messages are not compiled, not even the warnings, and spdlog and fmt are not
needed. The plug‑ins built with that package follow the option. The errors that stop the simulation are still shown.

## Key Interfaces and Classes

To help you understand how PySysLinkBase works, here are some of the main interfaces and classes:

- **ISimulationBlock**  
  The abstract base class representing a simulation block. It defines essential methods such as:
  - `GetId()` and `GetName()`
  - `GetDescription()`, how the messages name the block: `'name' (class, id ...)`. The engine adds it to the errors of the blocks, so they do not need to name themselves
  - `GetSampleTime()` and `SetSampleTime()`
  - `GetInputPorts()`, `GetOutputPorts()`
  - `ComputeOutputsOfBlock()`
  - `UpdateStates()`, called once for each time hit after the outputs of all the blocks are computed. Blocks with memory must update it here, and not in `ComputeOutputsOfBlock()`
  
- **ModelParser**  
  Responsible for reading a YAML model file and converting it into a simulation model (i.e. a network of blocks and links).

- **SimulationModel**  
  Represents the complete simulation model. It holds collections of simulation blocks and port links, and provides methods for obtaining connected blocks, ordering blocks for simulation, and propagating sample times.

- **SimulationManager**  
  Manages the simulation execution. It processes the model’s blocks over time, handles the simulation time steps, and directs the simulation workflow.

- **IBlockFactory**  
  An interface for factories that create concrete simulation blocks. This allows the simulation engine to remain decoupled from specific block implementations. Each plugin can define its own derived class of **ISimulationBlock**, and register a concrete implementation of **IBlockFactory** to create them.

- **BlockTypeSupportPluginLoader**  
  Responsible for dynamically loading plug‑ins (BlockTypeSupports) that extend the simulation engine with new block types.

- **PortsAndSignalValues (Port, InputPort, OutputPort, SignalValue, UnknownTypeSignalValue)**  
  These classes handle the signal values that flow between simulation blocks. They provide methods for value copying, cloning, and type‐identification.

- **SampleTime**  
  Manages sample time information (discrete, continuous, inherited, multirate, etc.) for simulation blocks. This is critical for synchronizing block execution during simulation.

- **SpdlogManager**  
  Configures the level and the topics of the log messages. It is the only part of the engine that uses spdlog.

- **ContinuousAndOde**  
  Contains classes for handling continuous state simulation and ODE integration, including:
  - **ISimulationBlockWithContinuousStates** – Subtype of **ISimulationBlock**, which includes continuous states, and methods to enable the continuous time simulation:
    - GetContinuousStates(), SetContinuousStates()
    - GetContinousStateDerivatives()
    - GetContinuousStateJacobians()
  - **EulerForwardStepSolver**, **OdeintStepSolver** – Implement different numerical integration schemes.
  - **SolverFactory** – Creates instances of ODE solvers based on configuration.


## Plug‑in Loading in PySysLinkBase

PySysLinkBase supports an extensible architecture by dynamically loading plug‑ins that provide new block type supports. The core mechanism is implemented in the `BlockTypeSupportPluginLoader` class. Here’s an overview of how it works and what you need to do to create a new plug‑in:

```mermaid
graph TD
    %% Core Simulation Engine
    A[PySysLinkBase<br/>Core Engine]
    
    %% Block Interface
    B[BlockTypesBasicCpp<br/>Block Interface Definitions]
    
    %% Support Layer for C++ Blocks
    C[BlockTypeSupportsBasicCpp<br/>Plugin Loader & Support]
    
    %% Concrete Block Libraries
    D[BlockLibrariesBasicBlocksBasicCpp<br/>Concrete Blocks]
    F[Other Block Libraries]
    
    %% Python Bindings
    E[Python Bindings]

    I[Other BlockTypeSupports]

    %% Dependencies / Relationships

    A -->|Loads plugins via| C
    A -->|Can load additional|I
    C -->|Dynamically loads| D
    C -->|Can load additional| F
    E -->|Wraps/Exposes| A

    %% Optional: Show that BlockTypesBasicCpp is shared among Core and Support
    C -->|Implements based on| B
```

### How Plug‑in Loading Works

- **Scanning for Plug‑ins:**  
  The loader scans a specified directory (e.g., `/usr/local/lib`) for shared library files whose names start with `"libBlockTypeSupports"` and end with `".so"`. This filtering is done using a helper function (`FindSharedLibraries`) that also checks if a filename ends with the required suffix.

- **Loading Shared Libraries:**  
  For each matching shared library, the loader uses `dlopen` (or the Windows equivalent) to load the library into memory.

- **Retrieving Exported Functions:**  
  The plug‑in exports two functions using an extern "C" interface:
  1. **RegisterLogger** (optional):  
     - **Purpose:** To show the messages of the plug‑in in the log of the engine. `PSL_DEFINE_PLUGIN_LOGGER` defines it.  
     - **Signature:**  
       ```cpp
       extern "C" void RegisterLogger(const PslLogger* logger);
       ```
  2. **RegisterBlockFactories:**  
     - **Purpose:** To register one or more block factories provided by the plug‑in into a registry (a `std::map<std::string, std::shared_ptr<IBlockFactory>>`).  
     - **Signature:**  
       ```cpp
       extern "C" void RegisterBlockFactories(std::map<std::string, std::shared_ptr<IBlockFactory>>& registry);
       ```
  
- **Integrating the Plug‑in:**  
  After successfully loading a shared library, the loader calls:
  - `RegisterLogger`, if the plug‑in has it, to pass the logger of the engine.
  - `RegisterBlockFactories` to add the plug‑in’s block factories to the central registry.
  
- **Cleanup:**  
  Once the functions are called, the shared library handle is closed (using `dlclose`) while the registered factory objects remain available in the registry.

### What You Need to Do to Implement a New Plug‑in

If you want to create a new plug‑in for BlockTypeSupport (or a block library that extends BlockTypeSupport), follow these guidelines:

1. **Name Your Shared Library Appropriately:**  
   - The file must start with `libBlockTypeSupports` and end with `.so` (or the appropriate extension on your platform).

2. **Export the Required Functions:**  
   - **Extern "C":**  
     Use the `extern "C"` linkage specifier to prevent C++ name mangling.  
   - **Define the logger:**  
     Write `PSL_DEFINE_PLUGIN_LOGGER("plugin/my_plugin");` once, out of any namespace, and call `pysyslink_link_logging(<target>)` in the `CMakeLists.txt`. See [Log messages](#log-messages).  
   - **Implement `RegisterBlockFactories`:**  
     This function should receive a reference to a registry map. You must create one or more instances of your custom block factory (which implements `IBlockFactory`) and insert them into the map using a unique key (for example, the name of your block type).

3. **Compile as a Shared Library:**  
   - Ensure that your project is compiled as a shared library with Position‑Independent Code (PIC).
   - Link against the required dependencies (such as PySysLinkBase and any block type interfaces).

4. **Test Your Plug‑in:**  
   - Place your shared library in the designated plug‑in directory.
   - Run PySysLinkBase; the plug‑in loader will scan the directory, load your plug‑in, and register your block factories. Use `--verbose plugins,my_plugin` to verify that your functions are called correctly.
