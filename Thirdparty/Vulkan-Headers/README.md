Khronos' Vulkan C headers, version 1.3.275 (Apache-2.0, as each header says), as SDL 2.32.10 ships them in
`src/video/khronos`: `vulkan.h`, `vulkan_core.h`, `vk_platform.h`, `vulkan_win32.h` and the `vk_video` headers
`vulkan_core.h` includes. Taken by `tools/dev/vendor-vulkan-headers.sh`. Headers only: nothing here is linked.
