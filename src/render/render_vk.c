/* render_vk.c - the Vulkan backend of the render interface (rhi.h): the path for Linux/Steam Deck and other
 * platforms, and --renderer vulkan on Windows (ROADMAP Phase 5).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Vulkan 1.1, plain C. vulkan-1.dll (libvulkan.so.1) is loaded at run time and every function comes through
 * vkGetInstanceProcAddr, so nothing of the SDK is needed to build or run; the declarations are vk_min.h's (a copy of
 * the parts of the Khronos headers used here, tools/vkhdr.py) and the programs build/shaders/shaders_spirv.h's (the
 * same game.hlsl as D3D11, through DXC). It draws what the D3D11 backend draws, the same way:
 *
 *   - every pipeline of the closed list (rhi_pipelines.h) is made in rhi_create, for each topology (list, strip,
 *     lines) and each kind of target (the main one, rhi_target_create's), with a pipeline cache kept on disk
 *     (StrawberryRE.vkcache next to the exe); nothing is compiled while playing;
 *   - D3D's conventions stay: the viewport is flipped (negative height, core in 1.1) so clip space, winding and
 *     pixel centres are D3D11's, and the cull modes are D3D11's (clockwise = front);
 *   - the frame goes into an off-screen BGRA8 target with depth/stencil (D24S8, else D32S8; multisampled when asked,
 *     resolved at present), and rhi_present scales it onto the swap chain with the same program and aspect as D3D11;
 *   - plain render passes, begun when the first draw or clear needs one and ended by anything that must happen
 *     outside one (a texture update, a change of target, present). They load and store, so a pass can be split
 *     anywhere (dynamic rendering would save nothing here and is not in every 1.1 driver);
 *   - constants, rhi_draw_immediate's vertices and rhi_texture_update's pixels go into a per-frame host-visible
 *     stream buffer; the constants are three dynamic uniform buffers of descriptor set 0 (game.hlsl's layout), each
 *     texture has its own descriptor set (sets 1 and 2 = stages 0 and 1); when the stream is full the frame is
 *     submitted and waited for, and goes on in a new command buffer;
 *   - static buffers and textures are device-local, uploaded through staging buffers in an upload command buffer that
 *     is submitted before the frame's (or when 64 MB wait); memory comes from 64 MB blocks per memory type;
 *   - two frames in flight; what is destroyed while a frame may still use it waits for that frame's fence.
 * --debug turns on VK_LAYER_KHRONOS_validation when it is installed (the Vulkan SDK) and prints its warnings and
 * errors, each kind a few times; the objects left at the end are its errors too. The exclusive full screen of D3D11
 * is a window over the whole monitor here (Windows gives such a window the same flip path). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RHI_IMPL(name) rhi_vk_##name   /* rhi_backend.h: rhi.c calls these through rhi_ops_vk */
#include "rhi_backend.h"
#include "vk_min.h"
#include "../../build/shaders/shaders_spirv.h"

#define NFRAMES 2
#define STREAM_SIZE (16u << 20)        /* per frame: constants, immediate vertices, texture updates */
#define BLOCK_SIZE ((VkDeviceSize)64 << 20)
#define UPLOAD_FLUSH ((VkDeviceSize)64 << 20)
#define SKIN_CB_SIZE (65 * 16)
#define FIXED_CB_SIZE (5 * 16)
#define NODE_CB_SIZE (21 * 16)
#define NCB 3
#define NTOPO 3                        /* RHI_TRIANGLES, RHI_TRIANGLE_STRIP, RHI_LINES (fans become lists) */
enum { PASS_MAIN, PASS_TARGET, NPASS };

/* ---- the functions, loaded at run time ---- */
#define VK_GLOBAL_FUNCS(X) \
    X(vkCreateInstance) X(vkEnumerateInstanceExtensionProperties) X(vkEnumerateInstanceLayerProperties)
#define VK_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceFormatProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) \
    X(vkEnumerateDeviceExtensionProperties) X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR)
#define VK_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit) X(vkCreateSwapchainKHR) \
    X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) \
    X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) \
    X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkAllocateMemory) X(vkFreeMemory) \
    X(vkMapMemory) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) \
    X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) X(vkCreateRenderPass) X(vkDestroyRenderPass) \
    X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) X(vkCreateGraphicsPipelines) \
    X(vkDestroyPipeline) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateDescriptorSetLayout) \
    X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkFreeDescriptorSets) X(vkUpdateDescriptorSets) X(vkCmdBeginRenderPass) \
    X(vkCmdEndRenderPass) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) \
    X(vkCmdBindIndexBuffer) X(vkCmdDraw) X(vkCmdDrawIndexed) X(vkCmdSetViewport) X(vkCmdSetScissor) \
    X(vkCmdClearAttachments) X(vkCmdPipelineBarrier) X(vkCmdCopyBuffer) X(vkCmdCopyBufferToImage) \
    X(vkCmdCopyImageToBuffer) X(vkCmdResolveImage) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage)

static PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
static PFN_vkCreateDebugUtilsMessengerEXT vkCreateDebugUtilsMessengerEXT;
static PFN_vkDestroyDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT;
#ifdef _WIN32
static PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR;
#endif
#define VK_DECLARE(f) static PFN_##f f;
VK_GLOBAL_FUNCS(VK_DECLARE)
VK_INSTANCE_FUNCS(VK_DECLARE)
VK_DEVICE_FUNCS(VK_DECLARE)
#undef VK_DECLARE

/* ---- memory: 64 MB blocks per memory type, first fit (a level makes a few thousand buffers and textures; Vulkan
 * promises only 4096 allocations) ---- */
typedef struct { VkDeviceSize off, size; } Range;
typedef struct Block {
    VkDeviceMemory mem;
    VkDeviceSize size;
    uint32_t type;
    int image;                 /* buffers and images in separate blocks: no bufferImageGranularity to mind */
    int dedicated;             /* one large resource: freed with it */
    unsigned char *map;        /* host-visible blocks stay mapped */
    Range *free;
    int nfree, cap;
    struct Block *next;
} Block;
typedef struct { Block *b; VkDeviceSize off, size; } Alloc;

/* a destroyed object that a frame in flight may still use: released when that frame's fence has signalled */
typedef struct {
    VkBuffer buf;
    VkImage img;
    VkImageView view;
    VkFramebuffer fb;
    VkDescriptorSet set;
    VkDescriptorPool pool;
    Alloc mem;
} Garbage;
typedef struct { Garbage *v; int n, cap; } GarbageList;

typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkFence fence;
    VkSemaphore acquired;
    VkBuffer stream;
    Alloc stream_mem;
    VkDescriptorSet set0;      /* the three constant blocks in this frame's stream */
    GarbageList garbage;
} Frame;

struct RhiBuffer {
    VkBuffer buf;              /* static buffers */
    Alloc mem;
    RhiBufferKind kind;
    size_t size;
    int dynamic;               /* dynamic: the bytes are kept here and copied into the stream when drawn with */
    unsigned char *shadow;
    uint64_t epoch;            /* the command buffer whose stream holds the copy at soff (0: none) */
    VkDeviceSize soff;
};

struct RhiTexture {
    VkImage img;
    VkImageView view;
    Alloc mem;
    VkDescriptorSet set;       /* binding 0 = this texture: bound as set 1 (stage 0) or set 2 (stage 1) */
    VkDescriptorPool pool;
    VkFramebuffer fb;          /* rhi_target_create only */
    int w, h;
};

struct RhiDevice {
#ifdef _WIN32
    HMODULE dll;
    HWND hwnd;
    WINDOWPLACEMENT place;     /* the window before rhi_set_fullscreen */
    LONG style;
#else
    void *dll;
#endif
    int want_fs;
    VkInstance inst;
    VkDebugUtilsMessengerEXT messenger;
    VkSurfaceKHR surface;
    VkPhysicalDevice gpu;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties memprops;
    VkDevice dev;
    VkQueue queue;
    uint32_t qfam;
    VkFormat depth_fmt;
    int w, h, msaa, vsync;
    char name[320];
    Block *blocks;

    VkSampler samp, samp_clamp;
    VkDescriptorSetLayout set0_layout, blit_set0_layout, tex_layout;
    VkPipelineLayout layout, blit_layout;
    VkDescriptorPool set0_pool;
    VkDescriptorSet blit_set0;
    VkDescriptorPool tex_pool[64];
    int ntex_pool;
    VkRenderPass rp[NPASS], rp_swap;
    VkPipelineCache cache;
    VkPipeline pipe[RHI_PIPE_COUNT][NTOPO][NPASS], blit_pipe;
    VkShaderModule vs[RHI_VS_COUNT], ps[RHI_PS_COUNT], vs_blit, ps_blit;

    /* the main target; resolved = color without MSAA */
    VkImage color, resolved, depth;
    Alloc color_mem, resolved_mem, depth_mem;
    VkImageView color_view, resolved_view, depth_view;
    VkFramebuffer main_fb;
    VkDescriptorSet main_set;  /* resolved, for present's blit */
    VkDescriptorPool main_set_pool;

    VkSwapchainKHR swap;
    VkFormat swap_fmt;
    VkExtent2D swap_ext;
    uint32_t nimg;
    VkImage img[16];
    VkImageView img_view[16];
    VkFramebuffer img_fb[16];
    VkSemaphore present_sem[16];   /* per image: a semaphore is free again once its image comes back */
    int swap_dirty;

    Frame fr[NFRAMES];
    int fi;                    /* the frame being recorded */
    uint64_t epoch;            /* counts command buffers begun: what was put in the stream in another is gone */
    VkDeviceSize spos;         /* used bytes of fr[fi].stream */
    int rec;                   /* fr[fi].cb is recording */

    VkCommandPool up_pool;
    VkCommandBuffer up_cb;
    VkFence up_fence;
    int up_rec;
    GarbageList up_garbage;    /* the staging buffers of the recorded uploads */
    VkDeviceSize up_bytes;

    VkBuffer rb;               /* rhi_read_pixels */
    Alloc rb_mem;

    /* the state rhi.h sets, applied at the next draw */
    RhiTexture *target;
    int pass_active;
    int cur_pipe;
    VkPipeline bound_pipe;
    RhiTexture *tex[2], *white;
    int tex_dirty;
    RhiBuffer *vb[8], *dummy_vb;
    uint32_t vb_stride[8], vb_off[8];
    int nvb, vb_dirty;
    RhiBuffer *ib;
    uint32_t ib_off;
    int ib_dirty;
    unsigned char cbuf[NCB][SKIN_CB_SIZE];
    uint64_t cb_epoch[NCB];
    uint32_t cb_off[NCB];
    int set0_dirty;
    int vp_x, vp_y, vp_w, vp_h;
    float vp_zmin, vp_zmax;
    int vp_dirty;
    unsigned char *fan_tmp;
    size_t fan_cap;
    int stride_warned;

    struct { int32_t id; unsigned n; } seen[128];   /* --debug: how many of each message were printed */
    unsigned nseen, dropped, total;
};

static const VkDeviceSize cb_size[NCB] = { SKIN_CB_SIZE, FIXED_CB_SIZE, NODE_CB_SIZE };

static char err_buf[512];

const char *rhi_error(void) { return err_buf; }

static const char *vk_result_name(VkResult r)
{
    switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    default: return "VkResult";
    }
}

static void set_err(const char *what, VkResult r)
{
    snprintf(err_buf, sizeof err_buf, "Vulkan: %s failed (%s, %d)", what, vk_result_name(r), (int)r);
}

static VkDeviceSize align_up(VkDeviceSize v, VkDeviceSize a) { return a > 1 ? (v + a - 1) / a * a : v; }

/* ---- memory ---- */
static int mem_type(RhiDevice *d, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags prefer)
{
    for (int pass = 0; pass < 2; pass++) {
        VkMemoryPropertyFlags f = pass ? want : want | prefer;
        for (uint32_t i = 0; i < d->memprops.memoryTypeCount; i++)
            if (bits & (1u << i) && (d->memprops.memoryTypes[i].propertyFlags & f) == f) return (int)i;
    }
    return -1;
}

static int range_insert(Block *b, int at, VkDeviceSize off, VkDeviceSize size)
{
    if (b->nfree == b->cap) {
        int cap = b->cap ? b->cap * 2 : 16;
        Range *r = realloc(b->free, (size_t)cap * sizeof *r);
        if (!r) return -1;
        b->free = r;
        b->cap = cap;
    }
    memmove(b->free + at + 1, b->free + at, (size_t)(b->nfree - at) * sizeof *b->free);
    b->free[at].off = off;
    b->free[at].size = size;
    b->nfree++;
    return 0;
}

static VkResult mem_alloc(RhiDevice *d, const VkMemoryRequirements *req, VkMemoryPropertyFlags want,
                          VkMemoryPropertyFlags prefer, int image, Alloc *out)
{
    int type = mem_type(d, req->memoryTypeBits, want, prefer);
    if (type < 0) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    int dedicated = req->size > BLOCK_SIZE / 2;
    for (Block *b = dedicated ? NULL : d->blocks; b; b = b->next) {
        if (b->type != (uint32_t)type || b->image != image || b->dedicated) continue;
        for (int i = 0; i < b->nfree; i++) {
            Range r = b->free[i];
            VkDeviceSize at = align_up(r.off, req->alignment);
            if (at + req->size > r.off + r.size) continue;
            VkDeviceSize tail = r.off + r.size - (at + req->size);
            if (at > r.off) {
                b->free[i].size = at - r.off;
                if (tail && range_insert(b, i + 1, at + req->size, tail)) return VK_ERROR_OUT_OF_HOST_MEMORY;
            } else if (tail) {
                b->free[i].off = at + req->size;
                b->free[i].size = tail;
            } else {
                memmove(b->free + i, b->free + i + 1, (size_t)(b->nfree - i - 1) * sizeof *b->free);
                b->nfree--;
            }
            out->b = b;
            out->off = at;
            out->size = req->size;
            return VK_SUCCESS;
        }
    }
    Block *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->size = dedicated ? req->size : BLOCK_SIZE;
    b->type = (uint32_t)type;
    b->image = image;
    b->dedicated = dedicated;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, b->size, (uint32_t)type };
    VkResult r = vkAllocateMemory(d->dev, &ai, NULL, &b->mem);
    if (r == VK_SUCCESS && d->memprops.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
        r = vkMapMemory(d->dev, b->mem, 0, VK_WHOLE_SIZE, 0, (void **)&b->map);
    if (r != VK_SUCCESS) {
        free(b);
        return r;
    }
    if (!dedicated && req->size < b->size && range_insert(b, 0, req->size, b->size - req->size)) {
        vkFreeMemory(d->dev, b->mem, NULL);
        free(b);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    b->next = d->blocks;
    d->blocks = b;
    out->b = b;
    out->off = 0;
    out->size = req->size;
    return VK_SUCCESS;
}

static void mem_free(RhiDevice *d, Alloc *a)
{
    Block *b = a->b;
    if (!b) return;
    a->b = NULL;
    if (b->dedicated) {
        for (Block **p = &d->blocks; *p; p = &(*p)->next)
            if (*p == b) {
                *p = b->next;
                break;
            }
        vkFreeMemory(d->dev, b->mem, NULL);
        free(b->free);
        free(b);
        return;
    }
    int i = 0;
    while (i < b->nfree && b->free[i].off < a->off) i++;
    int prev = i > 0 && b->free[i - 1].off + b->free[i - 1].size == a->off;
    int next = i < b->nfree && a->off + a->size == b->free[i].off;
    if (prev && next) {
        b->free[i - 1].size += a->size + b->free[i].size;
        memmove(b->free + i, b->free + i + 1, (size_t)(b->nfree - i - 1) * sizeof *b->free);
        b->nfree--;
    } else if (prev)
        b->free[i - 1].size += a->size;
    else if (next) {
        b->free[i].off = a->off;
        b->free[i].size += a->size;
    } else
        range_insert(b, i, a->off, a->size);   /* out of memory here only loses the range */
}

static unsigned char *mem_ptr(const Alloc *a) { return a->b && a->b->map ? a->b->map + a->off : NULL; }

static VkResult make_buffer(RhiDevice *d, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags want,
                            VkMemoryPropertyFlags prefer, VkBuffer *buf, Alloc *mem)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size ? size : 4, usage,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = vkCreateBuffer(d->dev, &bi, NULL, buf);
    if (r != VK_SUCCESS) return r;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d->dev, *buf, &req);
    r = mem_alloc(d, &req, want, prefer, 0, mem);
    if (r == VK_SUCCESS) r = vkBindBufferMemory(d->dev, *buf, mem->b->mem, mem->off);
    if (r != VK_SUCCESS) {
        vkDestroyBuffer(d->dev, *buf, NULL);
        *buf = VK_NULL_HANDLE;
        mem_free(d, mem);
    }
    return r;
}

static VkResult make_image(RhiDevice *d, int w, int h, int levels, VkFormat fmt, int samples, VkImageUsageFlags usage,
                           VkImageAspectFlags aspect, VkImage *img, Alloc *mem, VkImageView *view)
{
    VkImageCreateInfo ii;
    memset(&ii, 0, sizeof ii);
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent.width = (uint32_t)w;
    ii.extent.height = (uint32_t)h;
    ii.extent.depth = 1;
    ii.mipLevels = (uint32_t)levels;
    ii.arrayLayers = 1;
    ii.samples = (VkSampleCountFlagBits)samples;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult r = vkCreateImage(d->dev, &ii, NULL, img);
    if (r != VK_SUCCESS) return r;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(d->dev, *img, &req);
    r = mem_alloc(d, &req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 1, mem);
    if (r == VK_SUCCESS) r = vkBindImageMemory(d->dev, *img, mem->b->mem, mem->off);
    if (r == VK_SUCCESS) {
        VkImageViewCreateInfo vi;
        memset(&vi, 0, sizeof vi);
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = *img;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt;
        vi.subresourceRange.aspectMask = aspect;
        vi.subresourceRange.levelCount = (uint32_t)levels;
        vi.subresourceRange.layerCount = 1;
        r = vkCreateImageView(d->dev, &vi, NULL, view);
    }
    if (r != VK_SUCCESS) {
        vkDestroyImage(d->dev, *img, NULL);
        *img = VK_NULL_HANDLE;
        mem_free(d, mem);
    }
    return r;
}

/* ---- deferred destruction ---- */
static void garbage_add(GarbageList *l, const Garbage *g)
{
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        Garbage *v = realloc(l->v, (size_t)cap * sizeof *v);
        if (!v) return;   /* leaks the object rather than freeing it while it may be in use */
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n++] = *g;
}

static void garbage_free(RhiDevice *d, GarbageList *l)
{
    for (int i = 0; i < l->n; i++) {
        Garbage *g = &l->v[i];
        if (g->set) vkFreeDescriptorSets(d->dev, g->pool, 1, &g->set);
        if (g->fb) vkDestroyFramebuffer(d->dev, g->fb, NULL);
        if (g->view) vkDestroyImageView(d->dev, g->view, NULL);
        if (g->img) vkDestroyImage(d->dev, g->img, NULL);
        if (g->buf) vkDestroyBuffer(d->dev, g->buf, NULL);
        mem_free(d, &g->mem);
    }
    l->n = 0;
}

/* ---- barriers ---- */
static void barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags aspect, uint32_t levels, VkImageLayout from,
                    VkImageLayout to, VkPipelineStageFlags src_stage, VkAccessFlags src, VkPipelineStageFlags dst_stage,
                    VkAccessFlags dst)
{
    VkImageMemoryBarrier b;
    memset(&b, 0, sizeof b);
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.levelCount = levels;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cb, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &b);
}

/* ---- the upload command buffer: static buffers, textures, first layouts ---- */
static VkCommandBuffer upload_cb(RhiDevice *d)
{
    if (!d->up_rec) {
        VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                        VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
        vkBeginCommandBuffer(d->up_cb, &bi);
        d->up_rec = 1;
    }
    return d->up_cb;
}

/* everything recorded so far, done: before the frame's own submits, and when the staging buffers get large */
static VkResult upload_flush(RhiDevice *d)
{
    if (!d->up_rec) return VK_SUCCESS;
    d->up_rec = 0;
    VkResult r = vkEndCommandBuffer(d->up_cb);
    VkSubmitInfo si;
    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &d->up_cb;
    if (r == VK_SUCCESS) r = vkQueueSubmit(d->queue, 1, &si, d->up_fence);
    if (r == VK_SUCCESS) r = vkWaitForFences(d->dev, 1, &d->up_fence, VK_TRUE, UINT64_MAX);
    vkResetFences(d->dev, 1, &d->up_fence);
    vkResetCommandPool(d->dev, d->up_pool, 0);
    garbage_free(d, &d->up_garbage);
    d->up_bytes = 0;
    if (r != VK_SUCCESS) set_err("upload", r);
    return r;
}

/* a staging buffer holding size bytes of data (NULL: left for the caller to fill through *map), freed after the
 * upload flush */
static VkBuffer staging(RhiDevice *d, VkDeviceSize size, const void *data, unsigned char **map)
{
    if (d->up_bytes + size > UPLOAD_FLUSH && upload_flush(d) != VK_SUCCESS) return VK_NULL_HANDLE;
    Garbage g;
    memset(&g, 0, sizeof g);
    VkResult r = make_buffer(d, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, &g.buf,
                             &g.mem);
    if (r != VK_SUCCESS) {
        set_err("staging buffer", r);
        return VK_NULL_HANDLE;
    }
    if (data) memcpy(mem_ptr(&g.mem), data, (size_t)size);
    if (map) *map = mem_ptr(&g.mem);
    garbage_add(&d->up_garbage, &g);
    d->up_bytes += size;
    return g.buf;
}

/* ---- frames ---- */
static void begin_cmd(RhiDevice *d)
{
    if (d->rec) return;
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vkBeginCommandBuffer(d->fr[d->fi].cb, &bi);
    d->rec = 1;
    d->epoch++;
    d->bound_pipe = VK_NULL_HANDLE;
    d->set0_dirty = d->tex_dirty = d->vb_dirty = d->ib_dirty = d->vp_dirty = 1;
}

static void end_pass(RhiDevice *d)
{
    if (!d->pass_active) return;
    vkCmdEndRenderPass(d->fr[d->fi].cb);
    d->pass_active = 0;
}

static void begin_pass(RhiDevice *d)
{
    begin_cmd(d);
    if (d->pass_active) return;
    VkRenderPassBeginInfo bi;
    memset(&bi, 0, sizeof bi);
    bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    bi.renderPass = d->rp[d->target ? PASS_TARGET : PASS_MAIN];
    bi.framebuffer = d->target ? d->target->fb : d->main_fb;
    bi.renderArea.extent.width = (uint32_t)(d->target ? d->target->w : d->w);
    bi.renderArea.extent.height = (uint32_t)(d->target ? d->target->h : d->h);
    vkCmdBeginRenderPass(d->fr[d->fi].cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    d->pass_active = 1;
    d->bound_pipe = VK_NULL_HANDLE;   /* the other kind of pass has its own pipelines */
    d->vp_dirty = 1;
}

/* ends and submits the frame's command buffer (waiting for the acquired image and signalling present when given) */
static VkResult submit(RhiDevice *d, VkSemaphore wait, VkSemaphore signal)
{
    Frame *f = &d->fr[d->fi];
    end_pass(d);
    begin_cmd(d);   /* an empty frame still signals its fence */
    d->rec = 0;
    VkResult r = vkEndCommandBuffer(f->cb);
    VkResult u = upload_flush(d);
    if (r == VK_SUCCESS) r = u;
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si;
    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount = wait ? 1 : 0;
    si.pWaitSemaphores = &wait;
    si.pWaitDstStageMask = &stage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f->cb;
    si.signalSemaphoreCount = signal ? 1 : 0;
    si.pSignalSemaphores = &signal;
    if (r == VK_SUCCESS) r = vkQueueSubmit(d->queue, 1, &si, f->fence);
    if (r != VK_SUCCESS) set_err("vkQueueSubmit", r);
    return r;
}

/* the frame fi's fence, then its stream, its garbage and its command buffer are free again */
static void frame_wait(RhiDevice *d, int fi)
{
    Frame *f = &d->fr[fi];
    vkWaitForFences(d->dev, 1, &f->fence, VK_TRUE, UINT64_MAX);
    vkResetFences(d->dev, 1, &f->fence);
    garbage_free(d, &f->garbage);
    vkResetCommandPool(d->dev, f->pool, 0);
}

/* mid-frame: what is recorded so far is run to the end, and the frame goes on in a new command buffer (the passes
 * load what the last one stored) */
static VkResult flush_wait(RhiDevice *d)
{
    VkResult r = submit(d, VK_NULL_HANDLE, VK_NULL_HANDLE);
    if (r != VK_SUCCESS) return r;
    frame_wait(d, d->fi);
    d->spos = 0;
    begin_cmd(d);
    return VK_SUCCESS;
}

static VkDeviceSize stream_put(RhiDevice *d, const void *data, size_t size, VkDeviceSize align)
{
    VkDeviceSize off = align_up(d->spos, align);
    memcpy(mem_ptr(&d->fr[d->fi].stream_mem) + off, data, size);
    d->spos = off + size;
    return off;
}

/* ---- drawing ---- */
static const VkPrimitiveTopology topo_map[NTOPO] = { VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                                     VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
                                                     VK_PRIMITIVE_TOPOLOGY_LINE_LIST };
static const uint32_t layout_strides[RHI_LAYOUT_COUNT][6] = {
    { 12, 12, 16, 4, 4, 8 }, { 24 }, { 36 }, { 28 },
};
static const int layout_nbind[RHI_LAYOUT_COUNT] = { 6, 1, 1, 1 };

static int topo_index(RhiTopology t) { return t == RHI_TRIANGLE_STRIP ? 1 : t == RHI_LINES ? 2 : 0; }

/* the bytes the next draw may put in the stream: stale constant blocks and dynamic buffers, plus extra */
static VkDeviceSize stream_need(RhiDevice *d, VkDeviceSize extra)
{
    VkDeviceSize a = d->props.limits.minUniformBufferOffsetAlignment, need = extra + 16;
    for (int s = 0; s < NCB; s++)
        if (d->cb_epoch[s] != d->epoch) need += cb_size[s] + a;
    for (int i = 0; i < d->nvb; i++)
        if (d->vb[i] && d->vb[i]->dynamic && d->vb[i]->epoch != d->epoch) need += d->vb[i]->size + 16;
    if (d->ib && d->ib->dynamic && d->ib->epoch != d->epoch) need += d->ib->size + 16;
    return need;
}

static void stream_dynamic(RhiDevice *d, RhiBuffer *b)
{
    if (!b || !b->dynamic || b->epoch == d->epoch) return;
    b->soff = stream_put(d, b->shadow, b->size, 16);
    b->epoch = d->epoch;
}

/* before a draw: room in the stream for extra bytes (at the returned offset's caller's care), the stale blocks and
 * buffers copied in, the pass begun and everything bound. 0 = ready */
static int prepare(RhiDevice *d, RhiTopology t, VkDeviceSize extra)
{
    begin_cmd(d);
    if (extra + 4096 > STREAM_SIZE) return -1;
    if (d->spos + stream_need(d, extra) > STREAM_SIZE && flush_wait(d) != VK_SUCCESS) return -1;
    VkCommandBuffer cb = d->fr[d->fi].cb;
    for (int s = 0; s < NCB; s++)
        if (d->cb_epoch[s] != d->epoch) {
            d->cb_off[s] = (uint32_t)stream_put(d, d->cbuf[s], (size_t)cb_size[s],
                                                d->props.limits.minUniformBufferOffsetAlignment);
            d->cb_epoch[s] = d->epoch;
            d->set0_dirty = 1;
        }
    for (int i = 0; i < d->nvb; i++)
        if (d->vb[i] && d->vb[i]->dynamic && d->vb[i]->epoch != d->epoch) {
            stream_dynamic(d, d->vb[i]);
            d->vb_dirty = 1;
        }
    if (d->ib && d->ib->dynamic && d->ib->epoch != d->epoch) {
        stream_dynamic(d, d->ib);
        d->ib_dirty = 1;
    }
    begin_pass(d);
    int kind = d->target ? PASS_TARGET : PASS_MAIN;
    VkPipeline p = d->pipe[d->cur_pipe][topo_index(t)][kind];
    if (p != d->bound_pipe) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
        d->bound_pipe = p;
    }
    if (d->set0_dirty) {
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d->layout, 0, 1, &d->fr[d->fi].set0, NCB,
                                d->cb_off);
        d->set0_dirty = 0;
    }
    if (d->tex_dirty) {
        VkDescriptorSet s[2] = { (d->tex[0] ? d->tex[0] : d->white)->set, (d->tex[1] ? d->tex[1] : d->white)->set };
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d->layout, 1, 2, s, 0, NULL);
        d->tex_dirty = 0;
    }
    if (d->vp_dirty) {
        /* the D3D viewport, upside down: y + h going up by h, so clip space and winding stay D3D's */
        VkViewport vp = { (float)d->vp_x, (float)(d->vp_y + d->vp_h), (float)d->vp_w, -(float)d->vp_h, d->vp_zmin,
                          d->vp_zmax };
        VkRect2D sc;
        memset(&sc, 0, sizeof sc);
        sc.extent.width = (uint32_t)(d->target ? d->target->w : d->w);
        sc.extent.height = (uint32_t)(d->target ? d->target->h : d->h);
        vkCmdSetViewport(cb, 0, 1, &vp);
        vkCmdSetScissor(cb, 0, 1, &sc);
        d->vp_dirty = 0;
    }
    return 0;
}

static void check_strides(RhiDevice *d, const uint32_t *strides, int n)
{
    const RhiPipelineDesc *pd = &rhi_pipeline_desc[d->cur_pipe];
    if (d->stride_warned) return;
    for (int i = 0; i < n && i < layout_nbind[pd->layout]; i++)
        if (strides[i] != layout_strides[pd->layout][i]) {
            fprintf(stderr, "Vulkan: stream %d's stride is %u, pipeline %d's layout has %u (pipelines fix strides)\n",
                    i, strides[i], d->cur_pipe, layout_strides[pd->layout][i]);
            d->stride_warned = 1;
        }
}

static void bind_buffers(RhiDevice *d, int indexed)
{
    VkCommandBuffer cb = d->fr[d->fi].cb;
    if (d->vb_dirty && d->nvb) {
        VkBuffer bufs[8];
        VkDeviceSize offs[8];
        for (int i = 0; i < d->nvb; i++) {
            RhiBuffer *b = d->vb[i] ? d->vb[i] : d->dummy_vb;
            bufs[i] = b->dynamic ? d->fr[d->fi].stream : b->buf;
            offs[i] = (b->dynamic ? b->soff : 0) + (d->vb[i] ? d->vb_off[i] : 0);
        }
        vkCmdBindVertexBuffers(cb, 0, (uint32_t)d->nvb, bufs, offs);
        check_strides(d, d->vb_stride, d->nvb);
        d->vb_dirty = 0;
    }
    if (indexed && d->ib_dirty && d->ib) {
        RhiBuffer *b = d->ib;
        vkCmdBindIndexBuffer(cb, b->dynamic ? d->fr[d->fi].stream : b->buf, (b->dynamic ? b->soff : 0) + d->ib_off,
                             VK_INDEX_TYPE_UINT16);
        d->ib_dirty = 0;
    }
}

void rhi_draw(RhiDevice *d, RhiTopology t, uint32_t first, uint32_t n)
{
    if (!n || prepare(d, t, 0)) return;
    bind_buffers(d, 0);
    vkCmdDraw(d->fr[d->fi].cb, n, 1, first, 0);
}

void rhi_draw_indexed(RhiDevice *d, RhiTopology t, uint32_t first_index, uint32_t n, int32_t base_vertex)
{
    if (!n || !d->ib || prepare(d, t, 0)) return;
    bind_buffers(d, 1);
    vkCmdDrawIndexed(d->fr[d->fi].cb, n, 1, first_index, base_vertex, 0);
}

void rhi_draw_immediate(RhiDevice *d, RhiTopology t, const void *vertices, uint32_t n, uint32_t stride)
{
    if (t == RHI_TRIANGLE_FAN) {   /* (0, k, k+1) for each k: the same triangles in the same winding */
        if (n < 3) return;
        size_t need = (size_t)(n - 2) * 3 * stride;
        if (need > d->fan_cap) {
            unsigned char *p = realloc(d->fan_tmp, need);
            if (!p) return;
            d->fan_tmp = p;
            d->fan_cap = need;
        }
        const unsigned char *v = vertices;
        unsigned char *o = d->fan_tmp;
        for (uint32_t k = 1; k + 1 < n; k++) {
            memcpy(o, v, stride);
            memcpy(o + stride, v + (size_t)k * stride, stride);
            memcpy(o + 2 * (size_t)stride, v + (size_t)(k + 1) * stride, stride);
            o += 3 * (size_t)stride;
        }
        vertices = d->fan_tmp;
        n = (n - 2) * 3;
        t = RHI_TRIANGLES;
    }
    size_t bytes = (size_t)n * stride;
    if (!n || prepare(d, t, bytes + 16)) return;
    VkDeviceSize off = stream_put(d, vertices, bytes, 16);
    VkCommandBuffer cb = d->fr[d->fi].cb;
    vkCmdBindVertexBuffers(cb, 0, 1, &d->fr[d->fi].stream, &off);
    check_strides(d, &stride, 1);
    d->vb_dirty = 1;   /* the caller's buffers go back for the next rhi_draw */
    vkCmdDraw(cb, n, 1, 0, 0);
}

/* ---- the frame's state ---- */
void rhi_set_viewport(RhiDevice *d, int x, int y, int w, int h, float zmin, float zmax)
{
    d->vp_x = x;
    d->vp_y = y;
    d->vp_w = w;
    d->vp_h = h;
    d->vp_zmin = zmin;
    d->vp_zmax = zmax;
    d->vp_dirty = 1;
}

void rhi_set_target(RhiDevice *d, RhiTexture *t)
{
    if (t != d->target) end_pass(d);
    d->target = t;
    d->tex[0] = d->tex[1] = NULL;   /* as D3D11, which unbinds both: a target may still be bound as a texture */
    d->tex_dirty = 1;
    if (t)
        rhi_set_viewport(d, 0, 0, t->w, t->h, 0, 1);
    else
        rhi_set_viewport(d, 0, 0, d->w, d->h, 0, 1);
}

void rhi_begin_frame(RhiDevice *d)
{
    begin_cmd(d);
    rhi_set_target(d, NULL);
}

void rhi_clear(RhiDevice *d, int what, uint32_t bgra, float depth, uint8_t stencil)
{
    begin_pass(d);
    VkClearAttachment ca[2];
    uint32_t n = 0;
    memset(ca, 0, sizeof ca);
    if (what & RHI_CLEAR_COLOR) {
        ca[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ca[n].colorAttachment = 0;
        ca[n].clearValue.color.float32[0] = ((bgra >> 16) & 255) / 255.0f;
        ca[n].clearValue.color.float32[1] = ((bgra >> 8) & 255) / 255.0f;
        ca[n].clearValue.color.float32[2] = (bgra & 255) / 255.0f;
        ca[n].clearValue.color.float32[3] = (bgra >> 24) / 255.0f;
        n++;
    }
    if (!d->target && what & (RHI_CLEAR_DEPTH | RHI_CLEAR_STENCIL)) {
        ca[n].aspectMask = (what & RHI_CLEAR_DEPTH ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                           (what & RHI_CLEAR_STENCIL ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        ca[n].clearValue.depthStencil.depth = depth;
        ca[n].clearValue.depthStencil.stencil = stencil;
        n++;
    }
    if (!n) return;
    VkClearRect rect;
    memset(&rect, 0, sizeof rect);
    rect.rect.extent.width = (uint32_t)(d->target ? d->target->w : d->w);
    rect.rect.extent.height = (uint32_t)(d->target ? d->target->h : d->h);
    rect.layerCount = 1;
    vkCmdClearAttachments(d->fr[d->fi].cb, n, ca, 1, &rect);
}

void rhi_set_pipeline(RhiDevice *d, RhiPipeline p)
{
    d->cur_pipe = (int)p;
}

void rhi_set_constants(RhiDevice *d, int slot, const void *data, size_t size)
{
    if (slot < 0 || slot >= NCB) return;
    size_t cap = slot == 0 ? SKIN_CB_SIZE : slot == 1 ? 64 : NODE_CB_SIZE;
    if (size > cap) size = cap;
    memcpy(d->cbuf[slot], data, size);
    if (slot == 1) {   /* ScreenToClip: D3D9 pixel centres are on integers, Vulkan's (as D3D10+) on halves */
        float *s = (float *)(d->cbuf[1] + 64);
        s[0] = d->vp_w > 0 ? 2.0f / (float)d->vp_w : 0;
        s[1] = d->vp_h > 0 ? 2.0f / (float)d->vp_h : 0;
        s[2] = s[3] = 0.5f;
    }
    d->cb_epoch[slot] = 0;
}

void rhi_set_texture(RhiDevice *d, int stage, RhiTexture *t)
{
    if (stage < 0 || stage > 1) return;
    d->tex[stage] = t;
    d->tex_dirty = 1;
}

void rhi_set_vertex_buffers(RhiDevice *d, int n, RhiBuffer *const *b, const uint32_t *strides,
                            const uint32_t *offsets)
{
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        d->vb[i] = b[i];
        d->vb_stride[i] = strides[i];
        d->vb_off[i] = offsets ? offsets[i] : 0;
    }
    d->nvb = n;
    d->vb_dirty = 1;
}

void rhi_set_index_buffer(RhiDevice *d, RhiBuffer *b, uint32_t offset)
{
    d->ib = b;
    d->ib_off = offset;
    d->ib_dirty = 1;
}

/* ---- resources ---- */
RhiBuffer *rhi_buffer_create(RhiDevice *d, RhiBufferKind kind, size_t size, const void *data, int dynamic)
{
    RhiBuffer *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->kind = kind;
    b->size = kind == RHI_BUF_CONSTANT ? (size + 15) & ~(size_t)15 : size;
    b->dynamic = dynamic;
    if (dynamic) {   /* rewritten whole each time (D3D11's DISCARD): a copy in the stream per command buffer */
        b->shadow = calloc(1, b->size ? b->size : 1);
        if (!b->shadow) {
            free(b);
            return NULL;
        }
        if (data) memcpy(b->shadow, data, size);
        return b;
    }
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                               (kind == RHI_BUF_VERTEX ? VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                                : kind == RHI_BUF_INDEX16 ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                                : VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    VkResult r = make_buffer(d, b->size, usage, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, &b->buf, &b->mem);
    if (r != VK_SUCCESS) {
        set_err("vkCreateBuffer", r);
        free(b);
        return NULL;
    }
    if (data && size) {
        VkBuffer st = staging(d, size, data, NULL);
        if (!st) {
            rhi_buffer_destroy(d, b);
            return NULL;
        }
        VkCommandBuffer cb = upload_cb(d);
        VkBufferCopy c = { 0, 0, size };
        vkCmdCopyBuffer(cb, st, b->buf, 1, &c);
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT,
                               VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT |
                               VK_ACCESS_UNIFORM_READ_BIT };
        vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 1, &mb, 0,
                             NULL, 0, NULL);
    }
    return b;
}

void rhi_buffer_update(RhiDevice *d, RhiBuffer *b, const void *data, size_t size)
{
    if (!b || !b->dynamic) return;
    if (size > b->size) size = b->size;
    memcpy(b->shadow, data, size);
    b->epoch = 0;
    if (b == d->ib) d->ib_dirty = 1;
    d->vb_dirty = 1;
}

void rhi_buffer_destroy(RhiDevice *d, RhiBuffer *b)
{
    if (!b) return;
    for (int i = 0; i < d->nvb; i++)
        if (d->vb[i] == b) d->vb[i] = NULL;
    if (d->ib == b) d->ib = NULL;
    if (b->buf) {
        Garbage g;
        memset(&g, 0, sizeof g);
        g.buf = b->buf;
        g.mem = b->mem;
        garbage_add(&d->fr[d->fi].garbage, &g);
    }
    free(b->shadow);
    free(b);
}

/* one descriptor set per texture (binding 0 of tex_layout), from pools of 1024 */
static VkResult tex_set(RhiDevice *d, RhiTexture *t)
{
    VkResult r = VK_ERROR_OUT_OF_POOL_MEMORY;
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, VK_NULL_HANDLE, 1,
                                       &d->tex_layout };
    for (int i = d->ntex_pool - 1; i >= 0 && r != VK_SUCCESS; i--) {   /* the newest pool first */
        ai.descriptorPool = d->tex_pool[i];
        r = vkAllocateDescriptorSets(d->dev, &ai, &t->set);
    }
    if (r != VK_SUCCESS) {   /* all full (or none yet): one more */
        if (d->ntex_pool == (int)(sizeof d->tex_pool / sizeof d->tex_pool[0])) return r;
        VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1024 };
        VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL,
                                          VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT, 1024, 1, &ps };
        if ((r = vkCreateDescriptorPool(d->dev, &pi, NULL, &d->tex_pool[d->ntex_pool])) != VK_SUCCESS) return r;
        ai.descriptorPool = d->tex_pool[d->ntex_pool++];
        if ((r = vkAllocateDescriptorSets(d->dev, &ai, &t->set)) != VK_SUCCESS) return r;
    }
    t->pool = ai.descriptorPool;
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, t->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w;
    memset(&w, 0, sizeof w);
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = t->set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    return VK_SUCCESS;
}

/* an image, its view and set; levels as given (NULL levels: cleared to 0), then SHADER_READ_ONLY */
static RhiTexture *texture_make(RhiDevice *d, int w, int h, int nlevels, const void *const *levels, int target)
{
    RhiTexture *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->w = w;
    t->h = h;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                              (target ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
    VkResult r = make_image(d, w, h, nlevels, VK_FORMAT_B8G8R8A8_UNORM, 1, usage, VK_IMAGE_ASPECT_COLOR_BIT, &t->img,
                            &t->mem, &t->view);
    if (r == VK_SUCCESS) r = tex_set(d, t);
    if (r == VK_SUCCESS && target) {
        VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, d->rp[PASS_TARGET], 1,
                                       &t->view, (uint32_t)w, (uint32_t)h, 1 };
        r = vkCreateFramebuffer(d->dev, &fi, NULL, &t->fb);
    }
    if (r != VK_SUCCESS) {
        set_err("texture", r);
        rhi_texture_destroy(d, t);
        return NULL;
    }
    VkDeviceSize total = 0;
    for (int i = 0; levels && i < nlevels; i++) {
        VkDeviceSize lw = (VkDeviceSize)(w >> i > 0 ? w >> i : 1), lh = (VkDeviceSize)(h >> i > 0 ? h >> i : 1);
        total += lw * lh * 4;
    }
    unsigned char *map = NULL;
    VkBuffer st = total ? staging(d, total, NULL, &map) : VK_NULL_HANDLE;
    if (total && !st) {
        rhi_texture_destroy(d, t);
        return NULL;
    }
    VkCommandBuffer cb = upload_cb(d);
    barrier(cb, t->img, VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)nlevels, VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_WRITE_BIT);
    if (st) {
        VkBufferImageCopy c[16];
        VkDeviceSize off = 0;
        memset(c, 0, sizeof c);
        for (int i = 0; i < nlevels; i++) {
            uint32_t lw = (uint32_t)(w >> i > 0 ? w >> i : 1), lh = (uint32_t)(h >> i > 0 ? h >> i : 1);
            memcpy(map + off, levels[i], (size_t)lw * lh * 4);
            c[i].bufferOffset = off;
            c[i].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            c[i].imageSubresource.mipLevel = (uint32_t)i;
            c[i].imageSubresource.layerCount = 1;
            c[i].imageExtent.width = lw;
            c[i].imageExtent.height = lh;
            c[i].imageExtent.depth = 1;
            off += (VkDeviceSize)lw * lh * 4;
        }
        vkCmdCopyBufferToImage(cb, st, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)nlevels, c);
    } else {
        VkClearColorValue zero;
        memset(&zero, 0, sizeof zero);
        VkImageSubresourceRange sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)nlevels, 0, 1 };
        vkCmdClearColorImage(cb, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &sr);
    }
    barrier(cb, t->img, VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)nlevels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    return t;
}

RhiTexture *rhi_texture_create(RhiDevice *d, int w, int h, int nlevels, const void *const *levels)
{
    if (nlevels < 1 || nlevels > 16 || w < 1 || h < 1) return NULL;
    return texture_make(d, w, h, nlevels, levels, 0);
}

RhiTexture *rhi_texture_create_dynamic(RhiDevice *d, int w, int h)
{
    if (w < 1 || h < 1) return NULL;
    return texture_make(d, w, h, 1, NULL, 0);
}

/* in the frame's command buffer, outside a pass: draws before it read the old picture, draws after the new one */
void rhi_texture_update(RhiDevice *d, RhiTexture *t, const void *bgra)
{
    if (!t || !bgra) return;
    VkDeviceSize bytes = (VkDeviceSize)t->w * t->h * 4;
    if (bytes + 4096 > STREAM_SIZE) return;
    begin_cmd(d);
    if (d->spos + bytes + 16 > STREAM_SIZE && flush_wait(d) != VK_SUCCESS) return;
    end_pass(d);
    VkDeviceSize off = stream_put(d, bgra, (size_t)bytes, 16);
    VkCommandBuffer cb = d->fr[d->fi].cb;
    barrier(cb, t->img, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy c;
    memset(&c, 0, sizeof c);
    c.bufferOffset = off;
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageExtent.width = (uint32_t)t->w;
    c.imageExtent.height = (uint32_t)t->h;
    c.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cb, d->fr[d->fi].stream, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    barrier(cb, t->img, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
}

RhiTexture *rhi_target_create(RhiDevice *d, int w, int h)
{
    if (w < 1 || h < 1) return NULL;
    return texture_make(d, w, h, 1, NULL, 1);
}

void rhi_texture_destroy(RhiDevice *d, RhiTexture *t)
{
    if (!t) return;
    for (int i = 0; i < 2; i++)
        if (d->tex[i] == t) {
            d->tex[i] = NULL;
            d->tex_dirty = 1;
        }
    if (d->target == t) rhi_set_target(d, NULL);
    Garbage g;
    memset(&g, 0, sizeof g);
    g.img = t->img;
    g.view = t->view;
    g.fb = t->fb;
    g.set = t->set;
    g.pool = t->pool;
    g.mem = t->mem;
    garbage_add(&d->fr[d->fi].garbage, &g);
    free(t);
}

/* ---- the main target ---- */
static void free_main_target(RhiDevice *d)
{
    if (d->main_set_pool) vkDestroyDescriptorPool(d->dev, d->main_set_pool, NULL);
    d->main_set_pool = VK_NULL_HANDLE;
    if (d->main_fb) vkDestroyFramebuffer(d->dev, d->main_fb, NULL);
    d->main_fb = VK_NULL_HANDLE;
    if (d->resolved_view && d->resolved_view != d->color_view) vkDestroyImageView(d->dev, d->resolved_view, NULL);
    if (d->resolved && d->resolved != d->color) vkDestroyImage(d->dev, d->resolved, NULL);
    if (d->resolved_mem.b) mem_free(d, &d->resolved_mem);
    d->resolved_view = VK_NULL_HANDLE;
    d->resolved = VK_NULL_HANDLE;
    if (d->color_view) vkDestroyImageView(d->dev, d->color_view, NULL);
    if (d->color) vkDestroyImage(d->dev, d->color, NULL);
    mem_free(d, &d->color_mem);
    if (d->depth_view) vkDestroyImageView(d->dev, d->depth_view, NULL);
    if (d->depth) vkDestroyImage(d->dev, d->depth, NULL);
    mem_free(d, &d->depth_mem);
    d->color_view = d->depth_view = VK_NULL_HANDLE;
    d->color = d->depth = VK_NULL_HANDLE;
}

static VkResult make_main_target(RhiDevice *d)
{
    int ms = d->msaa > 1;
    VkResult r = make_image(d, d->w, d->h, 1, VK_FORMAT_B8G8R8A8_UNORM, d->msaa,
                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                            VK_IMAGE_USAGE_TRANSFER_DST_BIT | (ms ? 0 : VK_IMAGE_USAGE_SAMPLED_BIT),
                            VK_IMAGE_ASPECT_COLOR_BIT, &d->color, &d->color_mem, &d->color_view);
    if (r != VK_SUCCESS) return r;
    if (ms) {
        r = make_image(d, d->w, d->h, 1, VK_FORMAT_B8G8R8A8_UNORM, 1,
                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       VK_IMAGE_ASPECT_COLOR_BIT, &d->resolved, &d->resolved_mem, &d->resolved_view);
        if (r != VK_SUCCESS) return r;
    } else {
        d->resolved = d->color;
        d->resolved_view = d->color_view;
    }
    r = make_image(d, d->w, d->h, 1, d->depth_fmt, d->msaa,
                   VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, &d->depth, &d->depth_mem, &d->depth_view);
    if (r != VK_SUCCESS) return r;
    VkImageView att[2] = { d->color_view, d->depth_view };
    VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, d->rp[PASS_MAIN], 2, att,
                                   (uint32_t)d->w, (uint32_t)d->h, 1 };
    if ((r = vkCreateFramebuffer(d->dev, &fi, NULL, &d->main_fb)) != VK_SUCCESS) return r;

    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1 };
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    if ((r = vkCreateDescriptorPool(d->dev, &pi, NULL, &d->main_set_pool)) != VK_SUCCESS) return r;
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, d->main_set_pool, 1,
                                       &d->tex_layout };
    if ((r = vkAllocateDescriptorSets(d->dev, &ai, &d->main_set)) != VK_SUCCESS) return r;
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, d->resolved_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet w;
    memset(&w, 0, sizeof w);
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = d->main_set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(d->dev, 1, &w, 0, NULL);

    /* the first layouts, cleared: colour 0, depth 1, stencil 0 */
    VkCommandBuffer cb = upload_cb(d);
    VkClearColorValue zero;
    memset(&zero, 0, sizeof zero);
    VkImageSubresourceRange cr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdClearColorImage(cb, d->color, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &cr);
    barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    if (ms) {
        barrier(cb, d->resolved, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdClearColorImage(cb, d->resolved, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &cr);
        barrier(cb, d->resolved, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    }
    VkImageAspectFlags ds = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    VkClearDepthStencilValue one = { 1.0f, 0 };
    VkImageSubresourceRange dr = { ds, 0, 1, 0, 1 };
    barrier(cb, d->depth, ds, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdClearDepthStencilImage(cb, d->depth, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &one, 1, &dr);
    barrier(cb, d->depth, ds, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    return VK_SUCCESS;
}

/* with MSAA: color -> resolved, which stays SHADER_READ_ONLY between uses */
static void resolve(RhiDevice *d, VkCommandBuffer cb)
{
    barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    barrier(cb, d->resolved, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageResolve ir;
    memset(&ir, 0, sizeof ir);
    ir.srcSubresource.aspectMask = ir.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    ir.srcSubresource.layerCount = ir.dstSubresource.layerCount = 1;
    ir.extent.width = (uint32_t)d->w;
    ir.extent.height = (uint32_t)d->h;
    ir.extent.depth = 1;
    vkCmdResolveImage(cb, d->color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->resolved,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &ir);
    barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    barrier(cb, d->resolved, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
}

int rhi_read_pixels(RhiDevice *d, void *out)
{
    VkResult r = VK_SUCCESS;
    VkDeviceSize bytes = (VkDeviceSize)d->w * d->h * 4;
    if (!d->rb) {
        r = make_buffer(d, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, &d->rb, &d->rb_mem);
        if (r != VK_SUCCESS) {
            set_err("read-back buffer", r);
            return -1;
        }
    }
    begin_cmd(d);
    end_pass(d);
    VkCommandBuffer cb = d->fr[d->fi].cb;
    VkImage src = d->color;
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkAccessFlags access = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkAccessFlags written = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    if (d->msaa > 1) {   /* resolve's last barrier already made its write visible to transfers */
        resolve(d, cb);
        src = d->resolved;
        layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
        access = VK_ACCESS_SHADER_READ_BIT;
        written = 0;
    }
    barrier(cb, src, VK_IMAGE_ASPECT_COLOR_BIT, 1, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stage, written,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy c;
    memset(&c, 0, sizeof c);
    c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    c.imageSubresource.layerCount = 1;
    c.imageExtent.width = (uint32_t)d->w;
    c.imageExtent.height = (uint32_t)d->h;
    c.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(cb, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->rb, 1, &c);
    barrier(cb, src, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, stage, access);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT,
                           VK_ACCESS_HOST_READ_BIT };
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    if ((r = flush_wait(d)) != VK_SUCCESS) return -1;
    memcpy(out, mem_ptr(&d->rb_mem), (size_t)bytes);
    return 0;
}

/* ---- the swap chain ---- */
static void free_swap_images(RhiDevice *d)
{
    for (uint32_t i = 0; i < d->nimg; i++) {
        if (d->img_fb[i]) vkDestroyFramebuffer(d->dev, d->img_fb[i], NULL);
        if (d->img_view[i]) vkDestroyImageView(d->dev, d->img_view[i], NULL);
        if (d->present_sem[i]) vkDestroySemaphore(d->dev, d->present_sem[i], NULL);
        d->img_fb[i] = VK_NULL_HANDLE;
        d->img_view[i] = VK_NULL_HANDLE;
        d->present_sem[i] = VK_NULL_HANDLE;
    }
    d->nimg = 0;
}

static VkResult make_blit_pipeline(RhiDevice *d);

static VkResult make_swap_render_pass(RhiDevice *d)
{
    VkAttachmentDescription a;
    memset(&a, 0, sizeof a);
    a.format = d->swap_fmt;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp;
    memset(&sp, 0, sizeof sp);
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &ref;
    VkSubpassDependency dep = { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 };
    VkRenderPassCreateInfo ri = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 1, &a, 1, &sp, 1, &dep };
    return vkCreateRenderPass(d->dev, &ri, NULL, &d->rp_swap);
}

static VkResult make_swap_chain(RhiDevice *d)
{
    VkSurfaceCapabilitiesKHR caps;
    VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(d->gpu, d->surface, &caps);
    if (r != VK_SUCCESS) return r;
    VkExtent2D ext = caps.currentExtent;
    if (ext.width == 0xFFFFFFFFu) {
#ifdef _WIN32
        RECT rc;
        GetClientRect(d->hwnd, &rc);
        ext.width = (uint32_t)(rc.right - rc.left);
        ext.height = (uint32_t)(rc.bottom - rc.top);
#else
        ext.width = (uint32_t)d->w;
        ext.height = (uint32_t)d->h;
#endif
    }
    d->swap_dirty = 0;
    if (!ext.width || !ext.height) {   /* minimized: no swap chain until it has a size again */
        d->swap_dirty = 1;
        return VK_SUCCESS;
    }

    uint32_t nf = 0;
    VkSurfaceFormatKHR fmts[64];
    vkGetPhysicalDeviceSurfaceFormatsKHR(d->gpu, d->surface, &nf, NULL);
    if (nf > 64) nf = 64;
    r = vkGetPhysicalDeviceSurfaceFormatsKHR(d->gpu, d->surface, &nf, fmts);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !nf) return r != VK_SUCCESS ? r : VK_ERROR_INITIALIZATION_FAILED;
    VkSurfaceFormatKHR fmt = fmts[0];
    for (int want = 0; want < 2; want++) {   /* UNORM as D3D11's swap chain; the colours are not converted */
        VkFormat f = want ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM;
        uint32_t i = 0;
        while (i < nf && fmts[i].format != f) i++;
        if (i < nf) {
            fmt = fmts[i];
            break;
        }
    }
    uint32_t np = 0;
    VkPresentModeKHR modes[16];
    vkGetPhysicalDeviceSurfacePresentModesKHR(d->gpu, d->surface, &np, NULL);
    if (np > 16) np = 16;
    vkGetPhysicalDeviceSurfacePresentModesKHR(d->gpu, d->surface, &np, modes);
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;   /* always there: vsync */
    if (!d->vsync)
        for (int want = 0; want < 2 && mode == VK_PRESENT_MODE_FIFO_KHR; want++)
            for (uint32_t i = 0; i < np; i++)
                if (modes[i] == (want ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR)) mode = modes[i];

    uint32_t count = caps.minImageCount + 1;
    if (count < 2) count = 2;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha))
        for (uint32_t b = 1; b; b <<= 1)
            if (caps.supportedCompositeAlpha & b) {
                alpha = (VkCompositeAlphaFlagBitsKHR)b;
                break;
            }
    VkSwapchainCreateInfoKHR si;
    memset(&si, 0, sizeof si);
    si.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    si.surface = d->surface;
    si.minImageCount = count;
    si.imageFormat = fmt.format;
    si.imageColorSpace = fmt.colorSpace;
    si.imageExtent = ext;
    si.imageArrayLayers = 1;
    si.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    si.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    si.preTransform = caps.currentTransform;
    si.compositeAlpha = alpha;
    si.presentMode = mode;
    si.clipped = VK_TRUE;
    si.oldSwapchain = d->swap;
    VkSwapchainKHR swap;
    r = vkCreateSwapchainKHR(d->dev, &si, NULL, &swap);
    free_swap_images(d);
    if (d->swap) vkDestroySwapchainKHR(d->dev, d->swap, NULL);
    d->swap = VK_NULL_HANDLE;
    if (r != VK_SUCCESS) return r;
    d->swap = swap;
    d->swap_ext = ext;

    if (fmt.format != d->swap_fmt || !d->rp_swap) {   /* the blit's pass and pipeline follow the format */
        if (d->blit_pipe) vkDestroyPipeline(d->dev, d->blit_pipe, NULL);
        if (d->rp_swap) vkDestroyRenderPass(d->dev, d->rp_swap, NULL);
        d->blit_pipe = VK_NULL_HANDLE;
        d->rp_swap = VK_NULL_HANDLE;
        d->swap_fmt = fmt.format;
        if ((r = make_swap_render_pass(d)) != VK_SUCCESS || (r = make_blit_pipeline(d)) != VK_SUCCESS) return r;
    }

    uint32_t n = 0;
    vkGetSwapchainImagesKHR(d->dev, d->swap, &n, NULL);
    if (n > 16) n = 16;
    if ((r = vkGetSwapchainImagesKHR(d->dev, d->swap, &n, d->img)) != VK_SUCCESS && r != VK_INCOMPLETE) return r;
    d->nimg = n;
    for (uint32_t i = 0; i < n; i++) {
        VkImageViewCreateInfo vi;
        memset(&vi, 0, sizeof vi);
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = d->img[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt.format;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        if ((r = vkCreateImageView(d->dev, &vi, NULL, &d->img_view[i])) != VK_SUCCESS) return r;
        VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, d->rp_swap, 1,
                                       &d->img_view[i], ext.width, ext.height, 1 };
        if ((r = vkCreateFramebuffer(d->dev, &fi, NULL, &d->img_fb[i])) != VK_SUCCESS) return r;
        VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, NULL, 0 };
        if ((r = vkCreateSemaphore(d->dev, &sci, NULL, &d->present_sem[i])) != VK_SUCCESS) return r;
    }
    return VK_SUCCESS;
}

static void remake_swap_chain(RhiDevice *d)
{
    vkDeviceWaitIdle(d->dev);
    VkResult r = make_swap_chain(d);
    if (r != VK_SUCCESS) {
        set_err("swap chain", r);
        d->swap_dirty = 1;
    }
}

int rhi_resize(RhiDevice *d, int w, int h)
{
    if (w > 0 && h > 0 && (!d->swap || (uint32_t)w != d->swap_ext.width || (uint32_t)h != d->swap_ext.height))
        d->swap_dirty = 1;   /* made again at the next present, outside a frame */
    return 0;
}

/* a window over the whole monitor (as --view's borderless F11): Vulkan's exclusive mode is an extension
 * (VK_EXT_full_screen_exclusive) that Windows does not need for the same flip path */
int rhi_set_fullscreen(RhiDevice *d, int on)
{
    if (!on == !d->want_fs) return 0;
#ifdef _WIN32
    HWND h = d->hwnd;
    if (on) {
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        d->place.length = sizeof d->place;
        if (!GetWindowPlacement(h, &d->place) ||
            !GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            snprintf(err_buf, sizeof err_buf, "Vulkan: full screen: no monitor for the window");
            return -1;
        }
        d->style = GetWindowLongW(h, GWL_STYLE);
        SetWindowLongW(h, GWL_STYLE, (LONG)(d->style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(h, GWL_STYLE, d->style);
        SetWindowPlacement(h, &d->place);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                     SWP_FRAMECHANGED);
    }
#endif
    d->want_fs = on != 0;
    d->swap_dirty = 1;
    return 0;
}

int rhi_fullscreen(const RhiDevice *d) { return d->want_fs; }

void rhi_present(RhiDevice *d)
{
    begin_cmd(d);
    end_pass(d);
    Frame *f = &d->fr[d->fi];
    VkCommandBuffer cb = f->cb;
    if (d->swap_dirty) {
        /* outside a frame's commands: what is recorded so far goes first, then the swap chain is made again */
        if (flush_wait(d) == VK_SUCCESS) remake_swap_chain(d);
    }
    uint32_t idx = 0;
    VkSemaphore wait = VK_NULL_HANDLE, signal = VK_NULL_HANDLE;
    if (d->swap) {
        VkResult r = vkAcquireNextImageKHR(d->dev, d->swap, UINT64_MAX, f->acquired, VK_NULL_HANDLE, &idx);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            wait = f->acquired;
            signal = d->present_sem[idx];
            if (r == VK_SUBOPTIMAL_KHR) d->swap_dirty = 1;
        } else
            d->swap_dirty = 1;
    }
    if (wait) {
        if (d->msaa > 1)
            resolve(d, cb);
        else
            barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_SHADER_READ_BIT);
        VkClearValue black;
        memset(&black, 0, sizeof black);
        black.color.float32[3] = 1;
        VkRenderPassBeginInfo bi;
        memset(&bi, 0, sizeof bi);
        bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        bi.renderPass = d->rp_swap;
        bi.framebuffer = d->img_fb[idx];
        bi.renderArea.extent = d->swap_ext;
        bi.clearValueCount = 1;
        bi.pClearValues = &black;
        vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
        /* the largest rectangle of the render size's aspect that fits the window, as D3D11 */
        float ww = (float)d->swap_ext.width, wh = (float)d->swap_ext.height;
        float sx = ww / d->w, sy = wh / d->h, s = sx < sy ? sx : sy;
        float vw = d->w * s, vh = d->h * s;
        VkViewport vp = { (ww - vw) * 0.5f, (wh - vh) * 0.5f + vh, vw, -vh, 0, 1 };
        VkRect2D sc;
        memset(&sc, 0, sizeof sc);
        sc.extent = d->swap_ext;
        vkCmdSetViewport(cb, 0, 1, &vp);
        vkCmdSetScissor(cb, 0, 1, &sc);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d->blit_pipe);
        VkDescriptorSet sets[2] = { d->blit_set0, d->main_set };
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d->blit_layout, 0, 2, sets, 0, NULL);
        vkCmdDraw(cb, 3, 1, 0, 0);
        vkCmdEndRenderPass(cb);
        if (d->msaa == 1)
            barrier(cb, d->color, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    }
    if (submit(d, wait, signal) == VK_SUCCESS && wait) {
        VkPresentInfoKHR pi;
        memset(&pi, 0, sizeof pi);
        pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &signal;
        pi.swapchainCount = 1;
        pi.pSwapchains = &d->swap;
        pi.pImageIndices = &idx;
        VkResult r = vkQueuePresentKHR(d->queue, &pi);
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) d->swap_dirty = 1;
    }
    /* the next frame: its slot's last use is over when its fence is */
    d->fi = (d->fi + 1) % NFRAMES;
    frame_wait(d, d->fi);
    d->spos = 0;
}

/* ---- pipelines ---- */
static const struct { const uint32_t *code; size_t size; const char *entry; } vs_code[RHI_VS_COUNT] = {
    { spv_vs_skin2, sizeof spv_vs_skin2, "vs_skin2" },
    { spv_vs_cartoon, sizeof spv_vs_cartoon, "vs_cartoon" },
    { spv_vs_xyz, sizeof spv_vs_xyz, "vs_xyz" },
    { spv_vs_rhw, sizeof spv_vs_rhw, "vs_rhw" },
    { spv_vs_straight, sizeof spv_vs_straight, "vs_straight" },
    { spv_vs_lightsource, sizeof spv_vs_lightsource, "vs_lightsource" },
    { spv_vs_toon, sizeof spv_vs_toon, "vs_toon" },
    { spv_vs_outline, sizeof spv_vs_outline, "vs_outline" },
};
static const struct { const uint32_t *code; size_t size; const char *entry; } ps_code[RHI_PS_COUNT] = {
    { spv_ps_stage0, sizeof spv_ps_stage0, "ps_stage0" },
    { spv_ps_stage0_at, sizeof spv_ps_stage0_at, "ps_stage0" },
    { spv_ps_white, sizeof spv_ps_white, "ps_stage0" },
    { spv_ps_cartoon, sizeof spv_ps_cartoon, "ps_cartoon" },
    { spv_ps_toon, sizeof spv_ps_toon, "ps_toon" },
};

/* the vertex layouts of rhi.h, locations in game.hlsl's declaration order */
#define ATTR(loc, bind, fmt, off) { loc, bind, fmt, off }
static const VkVertexInputAttributeDescription at_skin[] = {     /* declaration 1: six streams */
    ATTR(0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0), ATTR(1, 1, VK_FORMAT_R32G32B32_SFLOAT, 0),
    ATTR(2, 2, VK_FORMAT_R32G32B32A32_SFLOAT, 0), ATTR(3, 3, VK_FORMAT_B8G8R8A8_UNORM, 0),
    ATTR(4, 4, VK_FORMAT_B8G8R8A8_UNORM, 0), ATTR(5, 5, VK_FORMAT_R32G32_SFLOAT, 0),
};
static const VkVertexInputAttributeDescription at_xyz_c_t[] = {  /* FVF 0x142 */
    ATTR(0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0), ATTR(1, 0, VK_FORMAT_B8G8R8A8_UNORM, 12),
    ATTR(2, 0, VK_FORMAT_R32G32_SFLOAT, 16),
};
static const VkVertexInputAttributeDescription at_xyz_n_c_t[] = {   /* FVF 0x152 */
    ATTR(0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0), ATTR(1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12),
    ATTR(2, 0, VK_FORMAT_B8G8R8A8_UNORM, 24), ATTR(3, 0, VK_FORMAT_R32G32_SFLOAT, 28),
};
static const VkVertexInputAttributeDescription at_rhw_c_t[] = {  /* FVF 0x144 */
    ATTR(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0), ATTR(1, 0, VK_FORMAT_B8G8R8A8_UNORM, 16),
    ATTR(2, 0, VK_FORMAT_R32G32_SFLOAT, 20),
};
static const struct { const VkVertexInputAttributeDescription *at; uint32_t n; } attrs[RHI_LAYOUT_COUNT] = {
    { at_skin, 6 }, { at_xyz_c_t, 3 }, { at_xyz_n_c_t, 4 }, { at_rhw_c_t, 3 },
};

/* the input locations a vertex program reads (a mask): its Input variables' Location decorations. A layout's
 * attribute that the program does not read is left out of the pipeline (straight.vsh has no use for 0x152's normal) */
static uint32_t spv_inputs(const uint32_t *w, size_t size)
{
    size_t n = size / 4;
    uint32_t bound = n > 5 ? w[3] : 0, mask = 0;   /* header: magic, version, generator, id bound, 0 */
    uint32_t *loc = calloc(bound ? bound : 1, sizeof *loc);
    unsigned char *input = calloc(bound ? bound : 1, 1);
    if (!loc || !input) {
        free(loc);
        free(input);
        return ~0u;   /* keep every attribute */
    }
    for (size_t i = 5; i < n;) {
        uint32_t op = w[i] & 0xFFFF, len = w[i] >> 16;
        if (!len || i + len > n) break;
        if (op == 71 && len >= 4 && w[i + 2] == 30 && w[i + 1] < bound) loc[w[i + 1]] = w[i + 3] + 1;   /* Location */
        if (op == 59 && len >= 4 && w[i + 3] == 1 && w[i + 2] < bound) input[w[i + 2]] = 1;   /* Variable, Input */
        i += len;
    }
    for (uint32_t id = 0; id < bound; id++)
        if (input[id] && loc[id] && loc[id] <= 32) mask |= 1u << (loc[id] - 1);
    free(loc);
    free(input);
    return mask;
}

static VkResult make_pipe(RhiDevice *d, const RhiPipelineDesc *p, int topo, int kind, VkPipeline *out)
{
    VkPipelineShaderStageCreateInfo st[2];
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = d->vs[p->vs];
    st[0].pName = vs_code[p->vs].entry;
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = d->ps[p->ps];
    st[1].pName = ps_code[p->ps].entry;

    VkVertexInputBindingDescription bind[6];
    for (int i = 0; i < layout_nbind[p->layout]; i++) {
        bind[i].binding = (uint32_t)i;
        bind[i].stride = layout_strides[p->layout][i];
        bind[i].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    }
    VkVertexInputAttributeDescription at[6];
    uint32_t nat = 0, used = spv_inputs(vs_code[p->vs].code, vs_code[p->vs].size);
    for (uint32_t i = 0; i < attrs[p->layout].n; i++)
        if (used & 1u << attrs[p->layout].at[i].location) at[nat++] = attrs[p->layout].at[i];
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, NULL, 0,
                                                (uint32_t)layout_nbind[p->layout], bind, nat, at };
    /* strips restart at 0xFFFF, as D3D11's always do */
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  topo_map[topo], topo == 1 ? VK_TRUE : VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1,
                                             NULL };
    VkPipelineRasterizationStateCreateInfo rs;
    memset(&rs, 0, sizeof rs);
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    /* clockwise = front as D3D11 (the flipped viewport keeps D3D's winding), so D3D9's CULL_CW culls front faces */
    rs.cullMode = p->cull == RHI_CULL_CW ? VK_CULL_MODE_FRONT_BIT : p->cull == RHI_CULL_CCW ? VK_CULL_MODE_BACK_BIT
                                                                                        : VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof ms);
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = (VkSampleCountFlagBits)(kind == PASS_MAIN ? d->msaa : 1);
    VkPipelineDepthStencilStateCreateInfo ds;
    memset(&ds, 0, sizeof ds);
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = p->depth != RHI_DEPTH_OFF;
    ds.depthWriteEnable = p->depth == RHI_DEPTH_WRITE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    ds.stencilTestEnable = p->stencil != RHI_STENCIL_OFF;
    VkStencilOpState so = { VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS, 0xFF,
                            0xFF, 0 };
    switch (p->stencil) {   /* RENDER_STATES.md §4.1; INCR/DECR wrap as D3D9's do */
    case RHI_STENCIL_SHADOW_INCR: so.passOp = VK_STENCIL_OP_INCREMENT_AND_WRAP; so.reference = 1; break;
    case RHI_STENCIL_SHADOW_DECR: so.passOp = VK_STENCIL_OP_DECREMENT_AND_WRAP; so.reference = 1; break;
    case RHI_STENCIL_SHADOW_FILL:
        so.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;   /* ref 0x80 <= stencil */
        so.passOp = VK_STENCIL_OP_ZERO;
        so.reference = 0x80;
        break;
    default: break;
    }
    ds.front = ds.back = so;
    VkPipelineColorBlendAttachmentState ba;
    memset(&ba, 0, sizeof ba);
    ba.blendEnable = p->blend != RHI_BLEND_OFF;
    /* SEPARATEALPHABLENDENABLE is FALSE in every draw: alpha blends with the colour factors */
    ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = p->blend == RHI_BLEND_ADD ? VK_BLEND_FACTOR_ONE
                                                                                : VK_BLEND_FACTOR_SRC_ALPHA;
    ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = p->blend == RHI_BLEND_ADD ? VK_BLEND_FACTOR_ONE
                                                                                : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    ba.colorBlendOp = ba.alphaBlendOp = VK_BLEND_OP_ADD;
    ba.colorWriteMask = p->color == RHI_COLOR_RGBA ? 0xF : p->color == RHI_COLOR_A ? VK_COLOR_COMPONENT_A_BIT
                      : VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    VkPipelineColorBlendStateCreateInfo cbs;
    memset(&cbs, 0, sizeof cbs);
    cbs.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cbs.attachmentCount = 1;
    cbs.pAttachments = &ba;
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };

    VkGraphicsPipelineCreateInfo pi;
    memset(&pi, 0, sizeof pi);
    pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pi.stageCount = 2;
    pi.pStages = st;
    pi.pVertexInputState = &vi;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &ds;
    pi.pColorBlendState = &cbs;
    pi.pDynamicState = &dy;
    pi.layout = d->layout;
    pi.renderPass = d->rp[kind];
    return vkCreateGraphicsPipelines(d->dev, d->cache, 1, &pi, NULL, out);
}

static VkResult make_blit_pipeline(RhiDevice *d)
{
    VkPipelineShaderStageCreateInfo st[2];
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = d->vs_blit;
    st[0].pName = "vs_blit";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = d->ps_blit;
    st[1].pName = "ps_blit";
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, NULL, 0, 0,
                                                NULL, 0, NULL };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                  VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, NULL, 1,
                                             NULL };
    VkPipelineRasterizationStateCreateInfo rs;
    memset(&rs, 0, sizeof rs);
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms;
    memset(&ms, 0, sizeof ms);
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState ba;
    memset(&ba, 0, sizeof ba);
    ba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cbs;
    memset(&cbs, 0, sizeof cbs);
    cbs.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cbs.attachmentCount = 1;
    cbs.pAttachments = &ba;
    static const VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dy = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dyn };
    VkGraphicsPipelineCreateInfo pi;
    memset(&pi, 0, sizeof pi);
    pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pi.stageCount = 2;
    pi.pStages = st;
    pi.pVertexInputState = &vi;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pColorBlendState = &cbs;
    pi.pDynamicState = &dy;
    pi.layout = d->blit_layout;
    pi.renderPass = d->rp_swap;
    return vkCreateGraphicsPipelines(d->dev, d->cache, 1, &pi, NULL, &d->blit_pipe);
}

/* the main pass and the targets' pass: load and store, so a pass can stop and go on anywhere in a frame */
static VkResult make_render_passes(RhiDevice *d)
{
    VkAttachmentDescription a[2];
    memset(a, 0, sizeof a);
    a[0].format = VK_FORMAT_B8G8R8A8_UNORM;
    a[0].samples = (VkSampleCountFlagBits)d->msaa;
    a[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    a[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a[0].initialLayout = a[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    a[1].format = d->depth_fmt;
    a[1].samples = (VkSampleCountFlagBits)d->msaa;
    a[1].loadOp = a[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    a[1].storeOp = a[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
    a[1].initialLayout = a[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference cref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference dref = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp;
    memset(&sp, 0, sizeof sp);
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &cref;
    sp.pDepthStencilAttachment = &dref;
    /* the pass before (or the transfers between): its writes done before this one's reads and writes */
    VkPipelineStageFlags att = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                               VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    VkAccessFlags att_rw = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    VkSubpassDependency dep[2] = {
        { VK_SUBPASS_EXTERNAL, 0, att | VK_PIPELINE_STAGE_TRANSFER_BIT,
          att | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
          VK_ACCESS_TRANSFER_WRITE_BIT, att_rw | VK_ACCESS_SHADER_READ_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, att, att | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
          att_rw | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, 0 },
    };
    VkRenderPassCreateInfo ri = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 2, a, 1, &sp, 2, dep };
    VkResult r = vkCreateRenderPass(d->dev, &ri, NULL, &d->rp[PASS_MAIN]);
    if (r != VK_SUCCESS) return r;
    /* a target: colour only, one sample, sampled between its passes */
    a[0].samples = VK_SAMPLE_COUNT_1_BIT;
    a[0].initialLayout = a[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    sp.pDepthStencilAttachment = NULL;
    ri.attachmentCount = 1;
    return vkCreateRenderPass(d->dev, &ri, NULL, &d->rp[PASS_TARGET]);
}

/* the most samples the device has, up to n */
static int samples(RhiDevice *d, int n)
{
    VkSampleCountFlags counts = d->props.limits.framebufferColorSampleCounts &
                                d->props.limits.framebufferDepthSampleCounts &
                                d->props.limits.framebufferStencilSampleCounts;
    while (n > 1 && !(counts & (VkSampleCountFlags)n)) n >>= 1;
    return n > 1 ? n : 1;
}

static VkResult make_pipes(RhiDevice *d)
{
    VkResult r = VK_SUCCESS;
    for (int i = 0; i < RHI_PIPE_COUNT; i++)
        for (int t = 0; t < NTOPO; t++)
            for (int k = 0; k < NPASS; k++)
                if ((r = make_pipe(d, &rhi_pipeline_desc[i], t, k, &d->pipe[i][t][k])) != VK_SUCCESS) return r;
    return r;
}

static void free_pipes(RhiDevice *d)
{
    for (int i = 0; i < RHI_PIPE_COUNT; i++)
        for (int t = 0; t < NTOPO; t++)
            for (int k = 0; k < NPASS; k++) {
                if (d->pipe[i][t][k]) vkDestroyPipeline(d->dev, d->pipe[i][t][k], NULL);
                d->pipe[i][t][k] = VK_NULL_HANDLE;
            }
}

/* the main target at another size or with other samples; the render passes and the pipelines know the samples */
static VkResult remake(RhiDevice *d, int w, int h, int msaa)
{
    VkResult r;
    int passes = msaa != d->msaa;
    free_main_target(d);
    if (d->rb) vkDestroyBuffer(d->dev, d->rb, NULL);   /* rhi_read_pixels' has the old size */
    d->rb = VK_NULL_HANDLE;
    mem_free(d, &d->rb_mem);
    d->w = w, d->h = h, d->msaa = msaa;
    if (passes) {
        free_pipes(d);
        for (int i = 0; i < NPASS; i++) {
            if (d->rp[i]) vkDestroyRenderPass(d->dev, d->rp[i], NULL);
            d->rp[i] = VK_NULL_HANDLE;
        }
        if ((r = make_render_passes(d)) != VK_SUCCESS || (r = make_pipes(d)) != VK_SUCCESS) return r;
    }
    if ((r = make_main_target(d)) != VK_SUCCESS) return r;
    return upload_flush(d);
}

int rhi_set_options(RhiDevice *d, int w, int h, int msaa, int vsync)
{
    int ow = d->w, oh = d->h, om = d->msaa;
    msaa = samples(d, msaa);
    if (!vsync != !d->vsync) d->swap_dirty = 1;   /* the present mode, at the next present */
    d->vsync = vsync;
    if (w == ow && h == oh && msaa == om) return msaa;
    d->target = NULL;
    VkResult r = flush_wait(d);
    vkDeviceWaitIdle(d->dev);
    if (r == VK_SUCCESS) r = remake(d, w, h, msaa);
    int rc = msaa;
    if (r != VK_SUCCESS) {
        set_err("the new render target", r);
        remake(d, ow, oh, om);
        rc = -1;
    }
    rhi_set_viewport(d, 0, 0, d->w, d->h, 0, 1);
    return rc;
}

/* ---- the pipeline cache on disk ---- */
#ifdef _WIN32
static void cache_path(wchar_t *out, size_t n)
{
    DWORD len = GetModuleFileNameW(NULL, out, (DWORD)n);
    if (!len || len >= n) {
        out[0] = 0;
        return;
    }
    wchar_t *slash = wcsrchr(out, L'\\');
    size_t at = slash ? (size_t)(slash - out) + 1 : 0;
    _snwprintf(out + at, n - at, L"StrawberryRE.vkcache");
    out[n - 1] = 0;
}
#define CACHE_FOPEN(mode) _wfopen(path, L##mode)
#else
static void cache_path(char *out, size_t n) { snprintf(out, n, "StrawberryRE.vkcache"); }
#define CACHE_FOPEN(mode) fopen(path, mode)
#endif

static VkResult make_cache(RhiDevice *d)
{
#ifdef _WIN32
    wchar_t path[MAX_PATH + 32];
#else
    char path[1024];
#endif
    cache_path(path, sizeof path / sizeof path[0]);
    void *data = NULL;
    size_t size = 0;
    FILE *f = path[0] ? CACHE_FOPEN("rb") : NULL;
    if (f) {   /* the driver checks the header (vendor, device, its own UUID) and ignores a cache not its own */
        if (!fseek(f, 0, SEEK_END)) {
            long n = ftell(f);
            if (n > 0 && n < (64L << 20) && !fseek(f, 0, SEEK_SET) && (data = malloc((size_t)n)) &&
                fread(data, 1, (size_t)n, f) == (size_t)n)
                size = (size_t)n;
        }
        fclose(f);
    }
    VkPipelineCacheCreateInfo ci = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, NULL, 0, size, size ? data : NULL };
    VkResult r = vkCreatePipelineCache(d->dev, &ci, NULL, &d->cache);
    if (r != VK_SUCCESS && size) {   /* a damaged file: start empty */
        ci.initialDataSize = 0;
        ci.pInitialData = NULL;
        r = vkCreatePipelineCache(d->dev, &ci, NULL, &d->cache);
    }
    free(data);
    return r;
}

static void save_cache(RhiDevice *d)
{
    size_t size = 0;
    if (!d->cache || vkGetPipelineCacheData(d->dev, d->cache, &size, NULL) != VK_SUCCESS || !size) return;
    void *data = malloc(size);
    if (!data) return;
    if (vkGetPipelineCacheData(d->dev, d->cache, &size, data) == VK_SUCCESS) {
#ifdef _WIN32
        wchar_t path[MAX_PATH + 32], tmp[MAX_PATH + 40];
        cache_path(path, sizeof path / sizeof path[0]);
        _snwprintf(tmp, sizeof tmp / sizeof tmp[0], L"%ls.tmp", path);
        tmp[sizeof tmp / sizeof tmp[0] - 1] = 0;
        FILE *f = path[0] ? _wfopen(tmp, L"wb") : NULL;
        if (f) {
            int ok = fwrite(data, 1, size, f) == size;
            if (fclose(f) || !ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
        }
#else
        char path[1024];
        cache_path(path, sizeof path);
        FILE *f = fopen(path, "wb");
        if (f) {
            fwrite(data, 1, size, f);
            fclose(f);
        }
#endif
    }
    free(data);
}

/* ---- --debug: the validation layer's messages ---- */
#define DEBUG_REPEAT 3   /* each message id is printed this many times, then only counted */

static VKAPI_ATTR VkBool32 VKAPI_CALL debug_cb(VkDebugUtilsMessageSeverityFlagBitsEXT sev,
                                               VkDebugUtilsMessageTypeFlagsEXT types,
                                               const VkDebugUtilsMessengerCallbackDataEXT *m, void *user)
{
    (void)types;
    RhiDevice *d = user;
    unsigned k = 0;
    d->total++;
    while (k < d->nseen && d->seen[k].id != m->messageIdNumber) k++;
    if (k == d->nseen && k < sizeof d->seen / sizeof d->seen[0]) {
        d->seen[k].id = m->messageIdNumber;
        d->seen[k].n = 0;
        d->nseen++;
    }
    if (k < d->nseen && d->seen[k].n++ < DEBUG_REPEAT) {
        char buf[2048];
        snprintf(buf, sizeof buf, "Vulkan validation %s: %s\n",
                 sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning",
                 m->pMessage ? m->pMessage : "?");
        fputs(buf, stderr);
#ifdef _WIN32
        OutputDebugStringA(buf);
#endif
    } else
        d->dropped++;
    return VK_FALSE;
}

/* ---- start and end ---- */
static RhiDevice *fail(RhiDevice *d, const char *what, VkResult r)
{
    set_err(what, r);
    rhi_destroy(d);
    return NULL;
}

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++)
        if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

/* the GPU: discrete first, then integrated, then any; Vulkan 1.1, a swap chain, a queue that draws and presents */
static int pick_gpu(RhiDevice *d)
{
    VkPhysicalDevice gpus[16];
    uint32_t n = 16;
    if (vkEnumeratePhysicalDevices(d->inst, &n, gpus) < 0) return -1;
    int best = -1, best_score = -1;
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(gpus[i], &p);
        if (p.apiVersion < VK_API_VERSION_1_1) continue;
        uint32_t ne = 0;
        vkEnumerateDeviceExtensionProperties(gpus[i], NULL, &ne, NULL);
        VkExtensionProperties *e = calloc(ne ? ne : 1, sizeof *e);
        if (!e) continue;
        vkEnumerateDeviceExtensionProperties(gpus[i], NULL, &ne, e);
        int swap = has_ext(e, ne, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        free(e);
        if (!swap) continue;
        uint32_t nq = 0;
        VkQueueFamilyProperties q[32];
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &nq, NULL);
        if (nq > 32) nq = 32;
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &nq, q);
        int fam = -1;
        for (uint32_t k = 0; k < nq && fam < 0; k++) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i], k, d->surface, &present);
            if (q[k].queueFlags & VK_QUEUE_GRAPHICS_BIT && present) fam = (int)k;
        }
        if (fam < 0) continue;
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(gpus[i], VK_FORMAT_B8G8R8A8_UNORM, &fp);
        if (!(fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT)) continue;   /* the D3DCOLOR inputs */
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                  : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
        if (score > best_score) {
            best = (int)i;
            best_score = score;
            d->gpu = gpus[i];
            d->qfam = (uint32_t)fam;
            d->props = p;
        }
    }
    return best;
}

RhiDevice *rhi_create(const RhiDesc *desc)
{
    if (desc->backend != RHI_BACKEND_AUTO && desc->backend != RHI_BACKEND_VULKAN) {
        snprintf(err_buf, sizeof err_buf, "Vulkan: not the backend asked for");
        return NULL;
    }
    RhiDevice *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->w = desc->width;
    d->h = desc->height;
    d->vsync = desc->vsync;
    d->msaa = desc->msaa > 1 ? desc->msaa : 1;
    d->epoch = 1;
#ifdef _WIN32
    d->hwnd = (HWND)desc->window;
    d->dll = LoadLibraryW(L"vulkan-1.dll");
    vkGetInstanceProcAddr = d->dll ? (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(d->dll, "vkGetInstanceProcAddr")
                                   : NULL;
#else
    d->dll = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    vkGetInstanceProcAddr = d->dll ? (PFN_vkGetInstanceProcAddr)dlsym(d->dll, "vkGetInstanceProcAddr") : NULL;
#endif
    if (!vkGetInstanceProcAddr) {
        snprintf(err_buf, sizeof err_buf, "Vulkan: no Vulkan loader (vulkan-1.dll) on this system");
        rhi_destroy(d);
        return NULL;
    }
#define LOAD_GLOBAL(f) \
    if (!(f = (PFN_##f)(void *)vkGetInstanceProcAddr(NULL, #f))) return fail(d, "loading " #f, VK_ERROR_INITIALIZATION_FAILED);
    VK_GLOBAL_FUNCS(LOAD_GLOBAL)
#undef LOAD_GLOBAL
    PFN_vkEnumerateInstanceVersion version_fn =
        (PFN_vkEnumerateInstanceVersion)(void *)vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    uint32_t version = VK_API_VERSION_1_0;
    if (version_fn) version_fn(&version);
    if (version < VK_API_VERSION_1_1) {
        snprintf(err_buf, sizeof err_buf, "Vulkan: the loader is Vulkan 1.0; 1.1 is needed");
        rhi_destroy(d);
        return NULL;
    }

    /* the instance: surface extensions, and with --debug the validation layer and its messages when installed */
    const char *exts[4];
    uint32_t next = 0;
    exts[next++] = VK_KHR_SURFACE_EXTENSION_NAME;
#ifdef _WIN32
    exts[next++] = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#endif
    const char *layer = "VK_LAYER_KHRONOS_validation";
    int validation = 0, utils = 0;
    if (desc->debug) {
        uint32_t nl = 0;
        vkEnumerateInstanceLayerProperties(&nl, NULL);
        VkLayerProperties *lp = calloc(nl ? nl : 1, sizeof *lp);
        if (lp && vkEnumerateInstanceLayerProperties(&nl, lp) >= 0)
            for (uint32_t i = 0; i < nl; i++)
                if (!strcmp(lp[i].layerName, layer)) validation = 1;
        free(lp);
        uint32_t ne = 0;
        vkEnumerateInstanceExtensionProperties(NULL, &ne, NULL);
        VkExtensionProperties *ep = calloc(ne ? ne : 1, sizeof *ep);
        if (ep && vkEnumerateInstanceExtensionProperties(NULL, &ne, ep) >= 0)
            utils = has_ext(ep, ne, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        free(ep);
        if (!validation)
            fprintf(stderr, "Vulkan: no validation layer (VK_LAYER_KHRONOS_validation: install the Vulkan SDK); "
                    "going on without it\n");
        if (utils) exts[next++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    }
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "StrawberryRE", 1, "StrawberryRE", 1,
                              VK_API_VERSION_1_1 };
    VkInstanceCreateInfo ii;
    memset(&ii, 0, sizeof ii);
    ii.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ii.pApplicationInfo = &app;
    ii.enabledLayerCount = validation ? 1 : 0;
    ii.ppEnabledLayerNames = &layer;
    ii.enabledExtensionCount = next;
    ii.ppEnabledExtensionNames = exts;
    VkResult r = vkCreateInstance(&ii, NULL, &d->inst);
    if (r != VK_SUCCESS) return fail(d, "vkCreateInstance", r);
#define LOAD_INSTANCE(f) \
    if (!(f = (PFN_##f)(void *)vkGetInstanceProcAddr(d->inst, #f))) return fail(d, "loading " #f, VK_ERROR_INITIALIZATION_FAILED);
    VK_INSTANCE_FUNCS(LOAD_INSTANCE)
#ifdef _WIN32
    LOAD_INSTANCE(vkCreateWin32SurfaceKHR)
#endif
#undef LOAD_INSTANCE
    if (utils) {
        vkCreateDebugUtilsMessengerEXT = (PFN_vkCreateDebugUtilsMessengerEXT)(void *)vkGetInstanceProcAddr(
            d->inst, "vkCreateDebugUtilsMessengerEXT");
        vkDestroyDebugUtilsMessengerEXT = (PFN_vkDestroyDebugUtilsMessengerEXT)(void *)vkGetInstanceProcAddr(
            d->inst, "vkDestroyDebugUtilsMessengerEXT");
        VkDebugUtilsMessengerCreateInfoEXT mi;
        memset(&mi, 0, sizeof mi);
        mi.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                         VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        mi.pfnUserCallback = debug_cb;
        mi.pUserData = d;
        if (vkCreateDebugUtilsMessengerEXT) vkCreateDebugUtilsMessengerEXT(d->inst, &mi, NULL, &d->messenger);
    }
#ifdef _WIN32
    VkWin32SurfaceCreateInfoKHR si = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, NULL, 0,
                                       GetModuleHandleW(NULL), d->hwnd };
    if ((r = vkCreateWin32SurfaceKHR(d->inst, &si, NULL, &d->surface)) != VK_SUCCESS)
        return fail(d, "vkCreateWin32SurfaceKHR", r);
#else
    return fail(d, "a window surface (only Windows so far)", VK_ERROR_EXTENSION_NOT_PRESENT);
#endif
    if (pick_gpu(d) < 0) return fail(d, "finding a Vulkan 1.1 GPU that can draw to the window", VK_ERROR_INCOMPATIBLE_DRIVER);
    vkGetPhysicalDeviceMemoryProperties(d->gpu, &d->memprops);

    float prio = 1;
    VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, d->qfam, 1, &prio };
    const char *dext = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo di;
    memset(&di, 0, sizeof di);
    di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = 1;
    di.ppEnabledExtensionNames = &dext;
    if ((r = vkCreateDevice(d->gpu, &di, NULL, &d->dev)) != VK_SUCCESS) return fail(d, "vkCreateDevice", r);
#define LOAD_DEVICE(f) \
    if (!(f = (PFN_##f)(void *)vkGetDeviceProcAddr(d->dev, #f))) return fail(d, "loading " #f, VK_ERROR_INITIALIZATION_FAILED);
    VK_DEVICE_FUNCS(LOAD_DEVICE)
#undef LOAD_DEVICE
    vkGetDeviceQueue(d->dev, d->qfam, 0, &d->queue);
    snprintf(d->name, sizeof d->name, "Vulkan %u.%u (%s)", VK_API_VERSION_MAJOR(d->props.apiVersion),
             VK_API_VERSION_MINOR(d->props.apiVersion), d->props.deviceName);

    /* formats: depth/stencil D24S8 as D3D11, else D32S8 (AMD has no D24S8); the sample count both allow */
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(d->gpu, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
    d->depth_fmt = fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
                 ? VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT;
    d->msaa = samples(d, d->msaa);

    /* command pools, fences, semaphores */
    VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                    VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, d->qfam };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, NULL, 0 };
    for (int i = 0; i < NFRAMES; i++) {
        Frame *f = &d->fr[i];
        if ((r = vkCreateCommandPool(d->dev, &pci, NULL, &f->pool)) != VK_SUCCESS) return fail(d, "command pool", r);
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, f->pool,
                                           VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        if ((r = vkAllocateCommandBuffers(d->dev, &ai, &f->cb)) != VK_SUCCESS) return fail(d, "command buffer", r);
        if ((r = vkCreateFence(d->dev, &fci, NULL, &f->fence)) != VK_SUCCESS ||
            (r = vkCreateSemaphore(d->dev, &sci, NULL, &f->acquired)) != VK_SUCCESS)
            return fail(d, "fences", r);
    }
    if ((r = vkCreateCommandPool(d->dev, &pci, NULL, &d->up_pool)) != VK_SUCCESS) return fail(d, "command pool", r);
    {
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, d->up_pool,
                                           VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        if ((r = vkAllocateCommandBuffers(d->dev, &ai, &d->up_cb)) != VK_SUCCESS) return fail(d, "command buffer", r);
        fci.flags = 0;
        if ((r = vkCreateFence(d->dev, &fci, NULL, &d->up_fence)) != VK_SUCCESS) return fail(d, "fences", r);
    }

    /* the one sampler of every draw (RENDER_STATES.md §3: WRAP, LINEAR min/mag/mip), and a clamped one for present */
    VkSamplerCreateInfo smi;
    memset(&smi, 0, sizeof smi);
    smi.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    smi.magFilter = smi.minFilter = VK_FILTER_LINEAR;
    smi.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    smi.addressModeU = smi.addressModeV = smi.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    smi.maxLod = VK_LOD_CLAMP_NONE;
    if ((r = vkCreateSampler(d->dev, &smi, NULL, &d->samp)) != VK_SUCCESS) return fail(d, "sampler", r);
    smi.addressModeU = smi.addressModeV = smi.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if ((r = vkCreateSampler(d->dev, &smi, NULL, &d->samp_clamp)) != VK_SUCCESS) return fail(d, "sampler", r);

    /* game.hlsl's sets: 0 = the blocks (0..2) and samplers (3, 4); 1, 2 = a texture each */
    VkSampler samps[2] = { d->samp, d->samp };
    VkDescriptorSetLayoutBinding b0[5];
    memset(b0, 0, sizeof b0);
    for (uint32_t i = 0; i < NCB; i++) {
        b0[i].binding = i;
        b0[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        b0[i].descriptorCount = 1;
        b0[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    }
    for (uint32_t i = 0; i < 2; i++) {
        b0[3 + i].binding = 3 + i;
        b0[3 + i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        b0[3 + i].descriptorCount = 1;
        b0[3 + i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        b0[3 + i].pImmutableSamplers = &samps[i];
    }
    VkDescriptorSetLayoutCreateInfo li = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 5, b0 };
    if ((r = vkCreateDescriptorSetLayout(d->dev, &li, NULL, &d->set0_layout)) != VK_SUCCESS)
        return fail(d, "descriptor set layout", r);
    VkDescriptorSetLayoutBinding bb = { 3, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                        &d->samp_clamp };
    li.bindingCount = 1;
    li.pBindings = &bb;
    if ((r = vkCreateDescriptorSetLayout(d->dev, &li, NULL, &d->blit_set0_layout)) != VK_SUCCESS)
        return fail(d, "descriptor set layout", r);
    VkDescriptorSetLayoutBinding bt = { 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    li.pBindings = &bt;
    if ((r = vkCreateDescriptorSetLayout(d->dev, &li, NULL, &d->tex_layout)) != VK_SUCCESS)
        return fail(d, "descriptor set layout", r);
    VkDescriptorSetLayout sl[3] = { d->set0_layout, d->tex_layout, d->tex_layout };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 3, sl, 0, NULL };
    if ((r = vkCreatePipelineLayout(d->dev, &pli, NULL, &d->layout)) != VK_SUCCESS) return fail(d, "pipeline layout", r);
    VkDescriptorSetLayout bl[2] = { d->blit_set0_layout, d->tex_layout };
    pli.setLayoutCount = 2;
    pli.pSetLayouts = bl;
    if ((r = vkCreatePipelineLayout(d->dev, &pli, NULL, &d->blit_layout)) != VK_SUCCESS)
        return fail(d, "pipeline layout", r);

    /* the frames' streams and their set 0, and present's set 0 */
    {
        VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NCB * NFRAMES },
                                       { VK_DESCRIPTOR_TYPE_SAMPLER, 2 * NFRAMES + 1 } };
        VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, NFRAMES + 1, 2, ps };
        if ((r = vkCreateDescriptorPool(d->dev, &pi, NULL, &d->set0_pool)) != VK_SUCCESS)
            return fail(d, "descriptor pool", r);
        VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, d->set0_pool, 1,
                                           &d->blit_set0_layout };
        if ((r = vkAllocateDescriptorSets(d->dev, &ai, &d->blit_set0)) != VK_SUCCESS) return fail(d, "descriptor set", r);
        ai.pSetLayouts = &d->set0_layout;
        for (int i = 0; i < NFRAMES; i++) {
            Frame *f = &d->fr[i];
            if ((r = make_buffer(d, STREAM_SIZE, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0,
                                 &f->stream, &f->stream_mem)) != VK_SUCCESS)
                return fail(d, "stream buffer", r);
            if ((r = vkAllocateDescriptorSets(d->dev, &ai, &f->set0)) != VK_SUCCESS) return fail(d, "descriptor set", r);
            VkDescriptorBufferInfo bi[NCB];
            VkWriteDescriptorSet w[NCB];
            memset(w, 0, sizeof w);
            for (int s = 0; s < NCB; s++) {
                bi[s].buffer = f->stream;
                bi[s].offset = 0;
                bi[s].range = cb_size[s];
                w[s].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w[s].dstSet = f->set0;
                w[s].dstBinding = (uint32_t)s;
                w[s].descriptorCount = 1;
                w[s].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                w[s].pBufferInfo = &bi[s];
            }
            vkUpdateDescriptorSets(d->dev, NCB, w, 0, NULL);
        }
    }

    if ((r = make_render_passes(d)) != VK_SUCCESS) return fail(d, "render passes", r);
    if ((r = make_main_target(d)) != VK_SUCCESS) return fail(d, "main render target", r);

    /* the programs and every pipeline of the list */
    VkShaderModuleCreateInfo smc = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, 0, NULL };
    for (int i = 0; i < RHI_VS_COUNT; i++) {
        smc.codeSize = vs_code[i].size;
        smc.pCode = vs_code[i].code;
        if ((r = vkCreateShaderModule(d->dev, &smc, NULL, &d->vs[i])) != VK_SUCCESS) return fail(d, "shader module", r);
    }
    for (int i = 0; i < RHI_PS_COUNT; i++) {
        smc.codeSize = ps_code[i].size;
        smc.pCode = ps_code[i].code;
        if ((r = vkCreateShaderModule(d->dev, &smc, NULL, &d->ps[i])) != VK_SUCCESS) return fail(d, "shader module", r);
    }
    smc.codeSize = sizeof spv_vs_blit;
    smc.pCode = spv_vs_blit;
    if ((r = vkCreateShaderModule(d->dev, &smc, NULL, &d->vs_blit)) != VK_SUCCESS) return fail(d, "shader module", r);
    smc.codeSize = sizeof spv_ps_blit;
    smc.pCode = spv_ps_blit;
    if ((r = vkCreateShaderModule(d->dev, &smc, NULL, &d->ps_blit)) != VK_SUCCESS) return fail(d, "shader module", r);
    if ((r = make_cache(d)) != VK_SUCCESS) return fail(d, "vkCreatePipelineCache", r);
    if ((r = make_pipes(d)) != VK_SUCCESS) return fail(d, "vkCreateGraphicsPipelines", r);
    if ((r = make_swap_chain(d)) != VK_SUCCESS) return fail(d, "swap chain", r);

    {   /* stage 0 with no texture reads white, as D3D9 does (RENDER_STATES.md §4.2) */
        static const uint32_t px = 0xFFFFFFFFu;
        const void *lv = &px;
        if (!(d->white = texture_make(d, 1, 1, 1, &lv, 0))) return fail(d, "white texture", VK_ERROR_INITIALIZATION_FAILED);
        static const uint32_t zero[64];
        if (!(d->dummy_vb = rhi_buffer_create(d, RHI_BUF_VERTEX, sizeof zero, zero, 0)))
            return fail(d, "a vertex buffer", VK_ERROR_INITIALIZATION_FAILED);
    }
    if ((r = upload_flush(d)) != VK_SUCCESS) return fail(d, "first upload", r);
    frame_wait(d, d->fi);   /* signalled at creation: now unsignalled, for the frame's submit */
    rhi_set_viewport(d, 0, 0, d->w, d->h, 0, 1);
    return d;
}

void rhi_destroy(RhiDevice *d)
{
    if (!d) return;
    if (d->dev) {
        vkDeviceWaitIdle(d->dev);
        if (d->rec) {   /* recorded but never submitted: end it so the pool can go */
            end_pass(d);
            vkEndCommandBuffer(d->fr[d->fi].cb);
            d->rec = 0;
        }
        if (d->up_rec) upload_flush(d);
        save_cache(d);
        if (d->white) rhi_texture_destroy(d, d->white);
        if (d->dummy_vb) rhi_buffer_destroy(d, d->dummy_vb);
        for (int i = 0; i < NFRAMES; i++) {
            Frame *f = &d->fr[i];
            garbage_free(d, &f->garbage);
            free(f->garbage.v);
            if (f->stream) vkDestroyBuffer(d->dev, f->stream, NULL);
            mem_free(d, &f->stream_mem);
            if (f->acquired) vkDestroySemaphore(d->dev, f->acquired, NULL);
            if (f->fence) vkDestroyFence(d->dev, f->fence, NULL);
            if (f->pool) vkDestroyCommandPool(d->dev, f->pool, NULL);
        }
        garbage_free(d, &d->up_garbage);
        free(d->up_garbage.v);
        if (d->up_fence) vkDestroyFence(d->dev, d->up_fence, NULL);
        if (d->up_pool) vkDestroyCommandPool(d->dev, d->up_pool, NULL);
        if (d->rb) vkDestroyBuffer(d->dev, d->rb, NULL);
        mem_free(d, &d->rb_mem);
        free_swap_images(d);
        if (d->swap) vkDestroySwapchainKHR(d->dev, d->swap, NULL);
        if (d->blit_pipe) vkDestroyPipeline(d->dev, d->blit_pipe, NULL);
        free_pipes(d);
        if (d->cache) vkDestroyPipelineCache(d->dev, d->cache, NULL);
        for (int i = 0; i < RHI_VS_COUNT; i++)
            if (d->vs[i]) vkDestroyShaderModule(d->dev, d->vs[i], NULL);
        for (int i = 0; i < RHI_PS_COUNT; i++)
            if (d->ps[i]) vkDestroyShaderModule(d->dev, d->ps[i], NULL);
        if (d->vs_blit) vkDestroyShaderModule(d->dev, d->vs_blit, NULL);
        if (d->ps_blit) vkDestroyShaderModule(d->dev, d->ps_blit, NULL);
        free_main_target(d);
        if (d->rp_swap) vkDestroyRenderPass(d->dev, d->rp_swap, NULL);
        for (int i = 0; i < NPASS; i++)
            if (d->rp[i]) vkDestroyRenderPass(d->dev, d->rp[i], NULL);
        for (int i = 0; i < d->ntex_pool; i++) vkDestroyDescriptorPool(d->dev, d->tex_pool[i], NULL);
        if (d->set0_pool) vkDestroyDescriptorPool(d->dev, d->set0_pool, NULL);
        if (d->layout) vkDestroyPipelineLayout(d->dev, d->layout, NULL);
        if (d->blit_layout) vkDestroyPipelineLayout(d->dev, d->blit_layout, NULL);
        if (d->set0_layout) vkDestroyDescriptorSetLayout(d->dev, d->set0_layout, NULL);
        if (d->blit_set0_layout) vkDestroyDescriptorSetLayout(d->dev, d->blit_set0_layout, NULL);
        if (d->tex_layout) vkDestroyDescriptorSetLayout(d->dev, d->tex_layout, NULL);
        if (d->samp) vkDestroySampler(d->dev, d->samp, NULL);
        if (d->samp_clamp) vkDestroySampler(d->dev, d->samp_clamp, NULL);
        while (d->blocks) {
            Block *b = d->blocks;
            d->blocks = b->next;
            vkFreeMemory(d->dev, b->mem, NULL);
            free(b->free);
            free(b);
        }
        vkDestroyDevice(d->dev, NULL);   /* the validation layer reports what was left here */
    }
    if (d->surface) vkDestroySurfaceKHR(d->inst, d->surface, NULL);
    if (d->messenger) vkDestroyDebugUtilsMessengerEXT(d->inst, d->messenger, NULL);
    if (d->inst) vkDestroyInstance(d->inst, NULL);
    if (d->messenger)
        fprintf(stderr, "Vulkan validation layer: %u warning%s or errors of %u kinds (%u repeats not printed)\n",
                d->total, d->total == 1 ? "" : "s", d->nseen, d->dropped);
    /* vulkan-1.dll stays loaded, as d3d11.dll does: drivers may keep threads of their own */
    free(d->fan_tmp);
    free(d);
}

const char *rhi_backend_name(const RhiDevice *d) { return d->name; }

RHI_BACKEND_OPS(vk, "Vulkan")
