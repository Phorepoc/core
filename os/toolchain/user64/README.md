# user64 -- the user runtime shared by the 64-bit ports

What euser carries on both 64-bit (LP64) architectures, arch-neutral C++: the e32atomics family on the compiler's
`__atomic` builtins (`atomics.cpp`; the I/O barrier is the one CPU-specific line), the C++ RTTI runtime's C-library
needs (`rtti.cpp`), and the definitions behind the type model's pointer-key markers (`ptrkey.cpp`). The arch dirs
`../arm64` and `../x64` list them in their `euser.tus`.
