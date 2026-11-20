/* What vkd3d's configure script would have found, for the one library taken here (libvkd3d-shader). */
#define PACKAGE_NAME "vkd3d"
#define PACKAGE_STRING "vkd3d"
#define PACKAGE_VERSION "1"
#define HAVE_BUILTIN_CLZ 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_POPCOUNT 1
#define HAVE_BUILTIN_ADD_OVERFLOW 1
#define HAVE_SYNC_ADD_AND_FETCH 1
#define HAVE_SYNC_BOOL_COMPARE_AND_SWAP 1
#define HAVE_SYNC_SUB_AND_FETCH 1
#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
#define HAVE_STRTOF_L 1
#endif
/* Temporary registers of a shader model 3 shader: the compiler holds more values at once than D3DX does, and large
 * materials pass Direct3D's 32. What is compiled here is read by the OpenGL renderer's translator, which takes these. */
#define VKD3D_SM3_TEMP_REGISTER_LIMIT 256
