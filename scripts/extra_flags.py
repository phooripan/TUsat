# Extra build flags that platformio.ini's build_flags cannot express.
Import("env")

# 1. Hardware-FPU flags for the linker and assembler too, so the hard-float
#    libc/libm are linked (build_flags only reach the compiler).
FPU_FLAGS = ["-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]
env.Append(LINKFLAGS=FPU_FLAGS, ASFLAGS=FPU_FLAGS, ASPPFLAGS=FPU_FLAGS)

# 2. C++ only (RadioLib): no exceptions, no RTTI, no locking around static
#    initialisation. Smaller code and no hidden heap use. C files are unaffected.
env.Append(CXXFLAGS=["-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"])
