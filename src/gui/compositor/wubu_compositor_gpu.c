/*
 * wubu_compositor_gpu.c -- Vulkan instance lifecycle for the compositor.
 */

#include "wubu_compositor_internal.h"
#include <vulkan/vulkan.h>

/* ================================================================
 * VSL GPU Integration
 * ================================================================ */

bool wubu_compositor_gpu_init(WuBuCompositor *comp) {
    if (!comp) return false;
    if (comp->vk_instance) return true;  /* idempotent */

    /* Real instance creation (Vulkan spec: vkCreateInstance verifies
     * layers/extensions and returns the instance or an error code).
     * No extensions/layers requested, so nothing can be "not present"
     * beyond the driver itself; VK_ERROR_INCOMPATIBLE_DRIVER means
     * no usable ICD -- reported honestly as false. */
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "WuBuCompositor",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "WuBuOS",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_0,
    };
    VkInstanceCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledLayerCount = 0,
        .enabledExtensionCount = 0,
    };
    VkInstance inst = VK_NULL_HANDLE;
    if (vkCreateInstance(&ci, NULL, &inst) != VK_SUCCESS) return false;
    comp->vk_instance = inst;
    return true;
}

void wubu_compositor_gpu_fini(WuBuCompositor *comp) {
    if (!comp || !comp->vk_instance) return;
    vkDestroyInstance(comp->vk_instance, NULL);
    comp->vk_instance = VK_NULL_HANDLE;
}
