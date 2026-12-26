package org.cryostasis.port;

/** Build-time policy for renderer IDs saved by the launcher and this port. */
final class RendererMode {
    static final boolean VULKAN_ENABLED = false;

    private RendererMode() {}

    static String normalize(String mode) {
        if (mode == null) return null;
        if ("gles".equals(mode)) return "gles";
        if (!VULKAN_ENABLED) return "gles";
        switch (mode) {
        case "vulkan": case "vulkan-turnip": case "vulkan-panvk": return mode;
        case "dxvk": return "vulkan";
        case "dxvk-turnip": return "vulkan-turnip";
        default: return null;
        }
    }
}
