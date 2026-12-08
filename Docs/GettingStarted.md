# Getting started

Miliastra++ is a C++23 library and optional compiler for building node graphs that Miliastra Wonderland can import. The library validates typed graphs and exports them through a deterministic GIA pipeline.

## What works

The core library builds without LLVM. It provides GraphIR, descriptor catalogues, GraphBuilder, persistent graph variables, structured execution, GraphIR JSON, and Client and Server Beyond exporters.

The optional `mppc` compiler accepts selected C++ gameplay constructs; it does not translate arbitrary C++. See [the compiler guide](Compiler.md) for the supported forms and examples.

Use [the build guide](Build.md) to configure and build the library and compiler. Use [the Sandbox guide](Sandbox.md) to import an artifact and assign a Client filter.

## Project structure

```text
Miliastra++/
├─ Source/Public/       public project headers
├─ Source/Private/      project implementation sources
└─ Vendor/              pinned dependencies and GIA schema
Tests/                  milestone test executables
Samples/Client/         Client Boolean Filter source examples
Samples/Server/         Server Entity source examples
Tools/Compiler/         optional compiler CLI and LibTooling frontend
Docs/                   build, compiler, and Sandbox guides
```

The compiler is opt-in. The GIL project integration track is separate from standalone GIA compilation.
