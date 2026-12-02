*Note: those 'system requirements' are only a baseline to have a working Newgoat: they aren't enforced by it.*

## amd64

- CPU: Intel CPU using a Nehalem microarchitecture or AMD CPU using a K10 architecture 
- Memory: 64 MiB

## rv64

- CPU: Any RV64G core. An RV64G core must support the following extensions on top of an RV64I instruction set:
    - M extension for integer multiplication/division
    - A extension for atomic instructions
    - F extension for single-precision floating points
    - D extension for double-precision floating points
    - Zicsr
    - Zifencei
- Memory: 64 MiB
