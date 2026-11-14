/* The SPIR-V back end (spirv.c) is left out: nothing in this engine asks for SPIR-V. */
#include "vkd3d_shader_private.h"

int spirv_compile(struct vsir_program *program, uint64_t config_flags,
        const struct vkd3d_shader_compile_info *compile_info,
        struct vkd3d_shader_code *out, struct vkd3d_shader_message_context *message_context)
{
    return VKD3D_ERROR_NOT_IMPLEMENTED;
}
