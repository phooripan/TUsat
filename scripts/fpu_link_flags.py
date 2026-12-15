# Passes the hardware-FPU flags to the linker and assembler as well, so the
# hard-float libc/libm are linked (build_flags only reach the compiler).
Import("env")

FPU_FLAGS = ["-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]
env.Append(LINKFLAGS=FPU_FLAGS, ASFLAGS=FPU_FLAGS, ASPPFLAGS=FPU_FLAGS)
