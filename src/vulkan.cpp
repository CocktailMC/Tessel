#include "atlas.hpp"
#include "renderer.hpp"
#include <vulkan/vulkan.hpp>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <cstring>
#include <array>
#include <charconv>
#include <cstdlib>
#include <unordered_map>
#include <numeric>

namespace tessel {
namespace {
constexpr uint32_t vertex[] = {
#include "gui.vert.inc"
};
constexpr uint32_t fragment[] = {
#include "gui.frag.inc"
};
constexpr auto stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
constexpr auto colorRange = vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor,0,1,0,1);

struct Mask : Texture {
    Tile tile;
    std::vector<uint32_t> words;
    explicit Mask(SDL_Surface* s) {
        w=s->w; h=s->h;
        words.resize((size_t(w)*h+3)/4);
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            Uint8 r,g,b,a;
            if (!SDL_ReadSurfacePixel(s,x,y,&r,&g,&b,&a))
                throw std::runtime_error(SDL_GetError());
            size_t i=size_t(y)*w+x;
            words[i/4]|=uint32_t(a)<<((i%4)*8);
        }
    }
};

// Matches the twelve-word instance layout in both shaders.
struct Quad { ct_rect dst, clip; uint32_t rgb, tile; float radius; uint32_t layer=0; };
static_assert(sizeof(Quad)==48);
struct GlyphRef { size_t index; std::shared_ptr<Mask> mask; };

struct Buffer {
    vk::UniqueDeviceMemory memory;
    vk::UniqueBuffer handle;
    size_t size=0;
};

struct FrameSlot {
    vk::CommandBuffer cmd;
    vk::DescriptorSet set;
    vk::UniqueSemaphore acquired;
    vk::UniqueFence finished;
    Buffer scene, staging;
    struct Resident { std::weak_ptr<SDL_Surface> image; uint32_t offset=0; };
    std::vector<Resident> residents;
};

class Vulkan final : public Renderer {
    SDL_Window* window;
    vk::UniqueInstance instance;
    vk::UniqueSurfaceKHR surface;
    vk::PhysicalDevice gpu;
    uint32_t family=0;
    vk::UniqueDevice device;
    vk::Queue queue;
    vk::UniqueCommandPool pool;
    vk::UniqueDescriptorSetLayout bindings;
    vk::UniqueDescriptorPool descriptors;
    vk::UniquePipelineLayout layout;
    vk::UniquePipeline pipeline;
    static constexpr uint32_t depth=2;
    std::array<FrameSlot,depth> slots;
    uint32_t current=0;
    Atlas cache;
    uint32_t maxLayers;
    const uint64_t budget;
    size_t batchLimit=0, maxSceneBytes=0;
    // Inline RGBA payload for rich text and pictures, outside the R8 glyph atlas.
    std::vector<uint32_t> rgba;
    // High bit distinguishes references from transient payload offsets on
    // the CPU only. The shaders always receive ordinary absolute offsets.
    static constexpr uint32_t sharedBit=1u<<31;
    std::vector<std::shared_ptr<SDL_Surface>> imagesThisFrame;
    std::unordered_map<const SDL_Surface*,uint32_t> imageIndex;
    size_t imageWords=0;
    void checkRasterBudget(size_t extra) const {
        const auto words=rgba.size()+imageWords+extra;
        if (words>16*1024*1024 || words*4+batchLimit*sizeof(Quad)>maxSceneBytes)
            throw std::length_error("RGBA frame exceeds budget");
    }
    static void copyPixels(uint32_t* dst,const SDL_Surface* s) {
        auto pixels=static_cast<const uint8_t*>(s->pixels);
        for (int y=0;y<s->h;++y)
            std::memcpy(dst+size_t(y)*s->w,pixels+size_t(y)*s->pitch,size_t(s->w)*4);
    }
    vk::ImageSubresourceRange atlasRange;
    vk::UniqueDeviceMemory atlasMemory;
    vk::UniqueImage atlas;
    vk::UniqueImageView atlasView;
    vk::UniqueSampler sampler;
    bool initialized=false;
    std::vector<GlyphRef> glyphs;
    std::vector<vk::BufferImageCopy> copies;
    std::vector<uint32_t> staging;
    vk::UniqueSwapchainKHR chain;
    std::vector<vk::Image> images;
    std::vector<vk::UniqueImageView> views;
    std::vector<vk::UniqueSemaphore> ready;
    vk::Extent2D extent, lastSize;
    vk::Format format=vk::Format::eUndefined;
    bool canRead=false, dirty=true;
    Buffer pixels;
    float size[2]{};
    std::vector<Quad> quads;
    SDL_Rect area{};
    int* ink=nullptr;

    void selectDevice() {
        for (auto physical:instance->enumeratePhysicalDevices()) {
            if (physical.getProperties().apiVersion<VK_API_VERSION_1_3) continue;
            auto features=physical.getFeatures2<vk::PhysicalDeviceFeatures2,vk::PhysicalDeviceVulkan13Features>();
            if (!features.get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering) continue;
            bool swap=false;
            for (auto ext:physical.enumerateDeviceExtensionProperties())
                if (!std::strcmp(ext.extensionName,VK_KHR_SWAPCHAIN_EXTENSION_NAME)) swap=true;
            if (!swap) continue;
            auto families=physical.getQueueFamilyProperties();
            for (uint32_t i=0;i<families.size();++i) {
                if ((families[i].queueFlags & vk::QueueFlagBits::eGraphics) &&
                    physical.getSurfaceSupportKHR(i,*surface)) {
                    gpu=physical;
                    family=i;
                    return;
                }
            }
        }
        throw std::runtime_error("Vulkan 1.3 device with dynamic rendering and graphics/present queue required");
    }

    void createPipeline() {
        auto vs=device->createShaderModuleUnique({{},sizeof(vertex),vertex});
        auto fs=device->createShaderModuleUnique({{},sizeof(fragment),fragment});
        vk::PipelineShaderStageCreateInfo shaders[]={
            {{},vk::ShaderStageFlagBits::eVertex,*vs,"main"},
            {{},vk::ShaderStageFlagBits::eFragment,*fs,"main"}
        };
        vk::PipelineVertexInputStateCreateInfo input;
        vk::PipelineInputAssemblyStateCreateInfo assembly({},vk::PrimitiveTopology::eTriangleStrip);
        vk::PipelineViewportStateCreateInfo viewport({},1,nullptr,1,nullptr);
        vk::PipelineRasterizationStateCreateInfo raster;
        raster.lineWidth=1;
        vk::PipelineMultisampleStateCreateInfo samples;
        using B=vk::BlendFactor;
        vk::PipelineColorBlendAttachmentState attachment(true,B::eSrcAlpha,B::eOneMinusSrcAlpha,
            vk::BlendOp::eAdd,B::eOne,B::eOneMinusSrcAlpha,vk::BlendOp::eAdd,vk::ColorComponentFlags(15));
        vk::PipelineColorBlendStateCreateInfo blend({},false,vk::LogicOp::eCopy,1,&attachment);
        vk::DynamicState states[]={vk::DynamicState::eViewport,vk::DynamicState::eScissor};
        vk::PipelineDynamicStateCreateInfo dynamic({},2,states);
        vk::PipelineRenderingCreateInfo rendering;
        rendering.setColorAttachmentFormats(format);
        vk::GraphicsPipelineCreateInfo info({},2,shaders,&input,&assembly,nullptr,&viewport,
            &raster,&samples,nullptr,&blend,&dynamic,*layout);
        info.pNext=&rendering;
        pipeline=device->createGraphicsPipelineUnique({},info).value;
    }

    bool resize(vk::Extent2D requested) {
        device->waitIdle();
        auto caps=gpu.getSurfaceCapabilitiesKHR(*surface);
        extent=caps.currentExtent;
        if (extent.width==UINT32_MAX) {
            extent.width=std::clamp(requested.width,caps.minImageExtent.width,caps.maxImageExtent.width);
            extent.height=std::clamp(requested.height,caps.minImageExtent.height,caps.maxImageExtent.height);
        }
        if (!extent.width || !extent.height) return false;
        auto formats=gpu.getSurfaceFormatsKHR(*surface);
        auto it=std::find_if(formats.begin(),formats.end(),[](auto f){
            return (f.format==vk::Format::eB8G8R8A8Unorm || f.format==vk::Format::eR8G8B8A8Unorm)
                && f.colorSpace==vk::ColorSpaceKHR::eSrgbNonlinear;
        });
        if (it==formats.end()) throw std::runtime_error("No RGBA8/BGRA8 UNORM Vulkan surface format");
        if (format!=it->format) {
            format=it->format;
            createPipeline();
        }
        uint32_t count=caps.minImageCount+1;
        if (caps.maxImageCount) count=std::min(count,caps.maxImageCount);
        auto usage=vk::ImageUsageFlags(vk::ImageUsageFlagBits::eColorAttachment);
        canRead=bool(caps.supportedUsageFlags & vk::ImageUsageFlagBits::eTransferSrc);
        if (canRead) usage|=vk::ImageUsageFlagBits::eTransferSrc;
        uint32_t alpha=uint32_t(caps.supportedCompositeAlpha);
        vk::SwapchainCreateInfoKHR info({},*surface,count,format,it->colorSpace,extent,1,usage,
            vk::SharingMode::eExclusive,0,nullptr,caps.currentTransform,
            vk::CompositeAlphaFlagBitsKHR(alpha & (0u-alpha)),vk::PresentModeKHR::eFifo,true,chain.get());
        views.clear();
        ready.clear();
        chain=device->createSwapchainKHRUnique(info);
        images=device->getSwapchainImagesKHR(*chain);
        for (auto image:images) {
            views.push_back(device->createImageViewUnique({{},image,vk::ImageViewType::e2D,format,{},colorRange}));
            ready.push_back(device->createSemaphoreUnique({}));
        }
        dirty=false;
        lastSize=requested;
        return true;
    }

    void reserve(Buffer& b,size_t bytes,vk::BufferUsageFlagBits usage) {
        if (b.size>=bytes) return;
        b.handle.reset();
        b.size=std::max<size_t>(4096,bytes);
        b.handle=device->createBufferUnique({{},b.size,usage});
        auto req=device->getBufferMemoryRequirements(*b.handle);
        auto props=gpu.getMemoryProperties();
        auto flags=vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent;
        for (uint32_t i=0;i<props.memoryTypeCount;++i) {
            if ((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags) {
                b.memory=device->allocateMemoryUnique({req.size,i});
                device->bindBufferMemory(*b.handle,*b.memory,0);
                return;
            }
        }
        throw std::runtime_error("No host coherent Vulkan memory");
    }

    // Query the driver's padded allocation size before releasing the old
    // image. Never charge two generations of device memory simultaneously.
    bool createAtlas(uint32_t layers) {
        using U=vk::ImageUsageFlagBits;
        constexpr auto fmt=vk::Format::eR8Unorm;
        uint32_t side=uint32_t(cache.side);
        auto candidate=device->createImageUnique({{},vk::ImageType::e2D,fmt,{side,side,1},1,layers,
            vk::SampleCountFlagBits::e1,vk::ImageTiling::eOptimal,U::eSampled|U::eTransferDst});
        auto req=device->getImageMemoryRequirements(*candidate);
        if (req.size>budget) return false;
        if (atlas) {
            device->waitIdle();
            atlasView.reset();
            atlas.reset();
            atlasMemory.reset();
        }
        auto props=gpu.getMemoryProperties();
        for (uint32_t i=0;i<props.memoryTypeCount;++i) {
            if ((req.memoryTypeBits&(1u<<i)) &&
                (props.memoryTypes[i].propertyFlags & vk::MemoryPropertyFlagBits::eDeviceLocal)) {
                atlasMemory=device->allocateMemoryUnique({req.size,i});
                break;
            }
        }
        if (!atlasMemory) throw std::runtime_error("No device-local glyph atlas memory");
        device->bindImageMemory(*candidate,*atlasMemory,0);
        atlasRange=vk::ImageSubresourceRange(vk::ImageAspectFlagBits::eColor,0,1,0,layers);
        atlasView=device->createImageViewUnique({{},*candidate,vk::ImageViewType::e2DArray,fmt,{},atlasRange});
        atlas=std::move(candidate);
        cache.grow(layers);
        initialized=false;
#ifdef TESSEL_TESTING
        atlasBytes=req.size;
        atlasPages=layers;
#endif
        return true;
    }

    bool expand() {
        const auto old=cache.layers;
        for (auto target=std::min(maxLayers,old*2);target>old;--target) {
            try {
                if (createAtlas(target)) return true;
            } catch (const vk::OutOfDeviceMemoryError&) {
                // Pressure may change after the requirements query.
                if (!atlas) {
                    atlasMemory.reset();
                    if (!createAtlas(old)) throw;
                    maxLayers=old;
                    return true; // Repack into the restored empty image.
                }
            }
            maxLayers=target-1;
        }
        return false;
    }

    size_t pack(size_t start,size_t limit,bool protectHits) {
        copies.clear();
        staging.clear();
        cache.begin();
        auto first=std::lower_bound(glyphs.begin(),glyphs.end(),start,
            [](const GlyphRef& ref,size_t i){ return ref.index<i; });
        auto last=std::lower_bound(first,glyphs.end(),limit,
            [](const GlyphRef& ref,size_t i){ return ref.index<i; });
        // Bound lookahead on overflow: never rescan a long suffix per batch.
        if (protectHits)
            for (auto it=first;it!=last;++it) cache.pin(it->mask->tile);
        for (auto it=first;it!=last;++it) {
            const auto& ref=*it;
            auto& m=*ref.mask;
            auto& tile=m.tile;
            if (cache.resident(tile)) {
                cache.touch(tile);
            } else {
                if (!cache.allocate(m.w,m.h,tile)) return ref.index;
                copies.emplace_back(staging.size()*4,0,0,
                    vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor,0,tile.layer,1),
                    vk::Offset3D(tile.x,tile.y,0),vk::Extent3D(m.w,m.h,1));
                staging.insert(staging.end(),m.words.begin(),m.words.end());
            }
            auto& quad=quads[ref.index];
            quad.tile=1+uint32_t(tile.x)+(uint32_t(tile.y)<<16);
            quad.layer=tile.layer;
        }
        return limit;
    }

    size_t uploadScene(FrameSlot& frame,size_t start) {
        size_t limit=start+std::min(batchLimit,quads.size()-start);
        size_t end=pack(start,limit,start==0);
        if (end<limit && start==0) {
            // Compact once before growing. No submitted batch refers to these
            // provisional placements, so they can be discarded.
            cache.clear();
            end=pack(start,limit,false);
        }
        while (end<limit && expand()) end=pack(start,limit,false);
        if (end==start && start<limit) throw std::runtime_error("Empty Vulkan draw batch");
        if (!staging.empty()) {
            size_t bytes=staging.size()*4;
            reserve(frame.staging,bytes,vk::BufferUsageFlagBits::eTransferSrc);
            std::memcpy(device->mapMemory(*frame.staging.memory,0,bytes),staging.data(),bytes);
            device->unmapMemory(*frame.staging.memory);
        }
        size_t bytes=(end-start)*sizeof(Quad);
        if (!bytes) return end;
        auto& scene=frame.scene;
        // A small change in the number of hover/focus quads should not
        // shift every raster. Place large images before volatile labels.
        constexpr size_t page=64*1024;
        auto align=[](size_t n) { return (n+page-1)/page*page; };
        const size_t header=imageWords ? std::min(align(bytes),batchLimit*sizeof(Quad)) : bytes;
        const size_t total=header+(imageWords+rgba.size())*4;
        if (total>maxSceneBytes) throw std::runtime_error("Vulkan scene exceeds storage buffer limit");
        if (scene.size<total) {
            frame.residents.clear();
            reserve(scene,imageWords ? std::min(align(total),maxSceneBytes) : total,
                    vk::BufferUsageFlagBits::eStorageBuffer);
        }
        std::vector<uint32_t> order(imagesThisFrame.size()), offsets(order.size());
        std::iota(order.begin(),order.end(),0u);
        auto words=[&](uint32_t i) {
            const auto& s=imagesThisFrame[i];
            return uint32_t(s->w)*s->h;
        };
        std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return words(a)>words(b);});
        frame.residents.resize(order.size());
        auto dst=static_cast<uint32_t*>(device->mapMemory(*scene.memory,0,total));
        std::memcpy(dst,quads.data()+start,bytes);
        uint32_t offset=uint32_t(header/4);
        for (size_t i=0;i<order.size();++i) {
            const auto index=order[i];
            const auto& image=imagesThisFrame[index];
            auto& slot=frame.residents[i];
            // Only compare with this fence-protected buffer. An expired
            // allocation cannot hit even if SDL recycles its address.
            if (slot.offset!=offset || slot.image.lock()!=image) {
                copyPixels(dst+offset,image.get());
                slot={image,offset};
#ifdef TESSEL_TESTING
                rasterBytes+=4*words(index);
            } else {
                ++rasterHits;
#endif
            }
            offsets[index]=offset;
            offset+=words(index);
        }
        if (!rgba.empty()) {
            std::memcpy(dst+offset,rgba.data(),rgba.size()*4);
#ifdef TESSEL_TESTING
            rasterBytes+=rgba.size()*4;
#endif
        }
        // Patch the mapped copy only, keeping retries and later batches valid.
        if (imageWords || !rgba.empty()) for (size_t i=start;i<end;++i) {
            if (quads[i].radius>=0) continue;
            auto tile=quads[i].tile;
            dst[(i-start)*12+9]=(tile&sharedBit) ? offsets[tile&~sharedBit] : offset+tile;
        }
        device->unmapMemory(*scene.memory);
        vk::DescriptorBufferInfo buffer(*scene.handle,0,total);
        vk::DescriptorImageInfo image(*sampler,*atlasView,vk::ImageLayout::eShaderReadOnlyOptimal);
        vk::WriteDescriptorSet writes[]={
            {frame.set,0,0,1,vk::DescriptorType::eStorageBuffer,nullptr,&buffer},
            {frame.set,1,0,1,vk::DescriptorType::eCombinedImageSampler,&image}
        };
        device->updateDescriptorSets(writes,{});
        return end;
    }

    void transferAtlas(FrameSlot& frame) {
        if (initialized && copies.empty()) return;
        using L=vk::ImageLayout;
        using S=vk::PipelineStageFlagBits;
        using A=vk::AccessFlagBits;
        auto& cmd=frame.cmd;
        // All frames use one queue. Finish earlier fragment reads before reusing any tile.
        vk::ImageMemoryBarrier before({},A::eTransferWrite,
            initialized ? L::eShaderReadOnlyOptimal : L::eUndefined,L::eTransferDstOptimal,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,*atlas,atlasRange);
        if (initialized) before.srcAccessMask=A::eShaderRead;
        cmd.pipelineBarrier(initialized ? S::eFragmentShader : S::eTopOfPipe,S::eTransfer,{},{},{},before);
        if (!copies.empty())
            cmd.copyBufferToImage(*frame.staging.handle,*atlas,L::eTransferDstOptimal,copies);
        vk::ImageMemoryBarrier after(A::eTransferWrite,A::eShaderRead,L::eTransferDstOptimal,
            L::eShaderReadOnlyOptimal,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,*atlas,atlasRange);
        cmd.pipelineBarrier(S::eTransfer,S::eFragmentShader,{},{},{},after);
    }

    void record(FrameSlot& frame,uint32_t index,size_t start,size_t end) {
        auto cmd=frame.cmd;
        using L=vk::ImageLayout;
        using S=vk::PipelineStageFlagBits;
        using A=vk::AccessFlagBits;
        cmd.reset();
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        transferAtlas(frame);
        auto transition=[&](L from,L to,S src,S dst,vk::AccessFlags reads,vk::AccessFlags writes){
            vk::ImageMemoryBarrier barrier(reads,writes,from,to,VK_QUEUE_FAMILY_IGNORED,
                VK_QUEUE_FAMILY_IGNORED,images[index],colorRange);
            cmd.pipelineBarrier(src,dst,{},{},{},barrier);
        };
        if (start==0)
            transition(L::eUndefined,L::eColorAttachmentOptimal,S::eColorAttachmentOutput,
                S::eColorAttachmentOutput,{},A::eColorAttachmentWrite);
        else
            transition(L::eColorAttachmentOptimal,L::eColorAttachmentOptimal,S::eColorAttachmentOutput,
                S::eColorAttachmentOutput,A::eColorAttachmentWrite,A::eColorAttachmentRead|A::eColorAttachmentWrite);
        vk::RenderingAttachmentInfo target;
        target.imageView=*views[index];
        target.imageLayout=L::eColorAttachmentOptimal;
        target.loadOp=start ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear;
        target.storeOp=vk::AttachmentStoreOp::eStore;
        target.clearValue.color=vk::ClearColorValue(245.f/255,246.f/255,242.f/255,1.f);
        vk::Rect2D rect({},extent);
        cmd.beginRendering({{},rect,1,0,1,&target});
        if (!quads.empty()) {
            cmd.bindPipeline(vk::PipelineBindPoint::eGraphics,*pipeline);
            cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,*layout,0,frame.set,{});
            cmd.setViewport(0,vk::Viewport(0,0,float(extent.width),float(extent.height),0,1));
            cmd.setScissor(0,rect);
            cmd.pushConstants(*layout,vk::ShaderStageFlagBits::eVertex,0,sizeof(size),size);
            cmd.draw(4,uint32_t(end-start),0,0);
        }
        cmd.endRendering();
        if (end<quads.size()) { cmd.end(); return; }
        if (ink) {
            if (!canRead || area.x<0 || area.y<0 || area.w<=0 || area.h<=0 ||
                uint32_t(area.x+area.w)>extent.width || uint32_t(area.y+area.h)>extent.height)
                throw std::runtime_error("Vulkan pixel probe unavailable");
            reserve(pixels,size_t(area.w)*area.h*4,vk::BufferUsageFlagBits::eTransferDst);
            transition(L::eColorAttachmentOptimal,L::eTransferSrcOptimal,S::eColorAttachmentOutput,
                S::eTransfer,A::eColorAttachmentWrite,A::eTransferRead);
            vk::BufferImageCopy copy(0,0,0,{vk::ImageAspectFlagBits::eColor,0,0,1},
                {area.x,area.y,0},{uint32_t(area.w),uint32_t(area.h),1});
            cmd.copyImageToBuffer(images[index],L::eTransferSrcOptimal,*pixels.handle,copy);
            vk::MemoryBarrier host(A::eTransferWrite,A::eHostRead);
            cmd.pipelineBarrier(S::eTransfer,S::eHost,{},host,{},{});
            transition(L::eTransferSrcOptimal,L::ePresentSrcKHR,S::eTransfer,S::eBottomOfPipe,A::eTransferRead,{});
        } else {
            transition(L::eColorAttachmentOptimal,L::ePresentSrcKHR,S::eColorAttachmentOutput,
                S::eBottomOfPipe,A::eColorAttachmentWrite,{});
        }
        cmd.end();
    }

public:
    Vulkan(SDL_Window* win,int side,uint32_t layers,uint64_t bytes):
        window(win),cache(side,1),maxLayers(layers),budget(bytes) {
        if (!layers || layers>256) throw std::invalid_argument("Invalid atlas page limit");
        uint32_t count=0;
        auto extensions=SDL_Vulkan_GetInstanceExtensions(&count);
        if (!extensions) throw std::runtime_error(SDL_GetError());
        vk::ApplicationInfo app("Cocktail Tessel",1,"Tessel",1,VK_API_VERSION_1_3);
        instance=vk::createInstanceUnique({{},&app,0,nullptr,count,extensions});
        VkSurfaceKHR raw{};
        if (!SDL_Vulkan_CreateSurface(window,*instance,nullptr,&raw))
            throw std::runtime_error(SDL_GetError());
        surface=vk::UniqueSurfaceKHR(raw,*instance);
        selectDevice();
        float priority=1;
        vk::DeviceQueueCreateInfo q({},family,1,&priority);
        const char* ext=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        vk::PhysicalDeviceVulkan13Features features;
        features.dynamicRendering=true;
        vk::DeviceCreateInfo info({},1,&q,0,nullptr,1,&ext);
        info.pNext=&features;
        device=gpu.createDeviceUnique(info);
        queue=device->getQueue(family,0);
        pool=device->createCommandPoolUnique({vk::CommandPoolCreateFlagBits::eResetCommandBuffer,family});
        auto limits=gpu.getProperties().limits;
        maxSceneBytes=limits.maxStorageBufferRange;
        batchLimit=std::min<size_t>(32768,limits.maxStorageBufferRange/sizeof(Quad));
        maxLayers=std::min(maxLayers,limits.maxImageArrayLayers);
        maxLayers=uint32_t(std::min<uint64_t>(maxLayers,budget/(uint64_t(side)*side)));
        if (!maxLayers || !createAtlas(1))
            throw std::runtime_error("Atlas budget cannot fit one image layer");
        sampler=device->createSamplerUnique({{},vk::Filter::eLinear,vk::Filter::eLinear});
        auto storage=vk::DescriptorType::eStorageBuffer;
        auto sampled=vk::DescriptorType::eCombinedImageSampler;
        vk::DescriptorSetLayoutBinding entries[]={{0,storage,1,stages},{1,sampled,1,vk::ShaderStageFlagBits::eFragment}};
        bindings=device->createDescriptorSetLayoutUnique({{},2,entries});
        vk::DescriptorPoolSize capacity[]={{storage,depth},{sampled,depth}};
        descriptors=device->createDescriptorPoolUnique({{},depth,2,capacity});
        vk::PushConstantRange range(vk::ShaderStageFlagBits::eVertex,0,sizeof(size));
        layout=device->createPipelineLayoutUnique({{},1,&*bindings,1,&range});
        for (auto& frame:slots) {
            frame.cmd=device->allocateCommandBuffers({*pool,vk::CommandBufferLevel::ePrimary,1})[0];
            frame.set=device->allocateDescriptorSets({*descriptors,1,&*bindings})[0];
            frame.acquired=device->createSemaphoreUnique({});
            frame.finished=device->createFenceUnique({vk::FenceCreateFlagBits::eSignaled});
        }
    }
    ~Vulkan() override { if (device) vkDeviceWaitIdle(*device); }

    std::shared_ptr<Texture> upload(SDL_Surface* s) override { return std::make_shared<Mask>(s); }
    void begin(int w,int h) override {
        size[0]=float(w); size[1]=float(h);
        quads.clear(); glyphs.clear(); rgba.clear();
        imagesThisFrame.clear(); imageIndex.clear(); imageWords=0;
        ink=nullptr;
    }
    void fill(ct_rect r,uint32_t rgb,float radius) override {
        quads.push_back({r,r,rgb,0,radius});
    }
    void glyph(ct_rect dst,ct_rect clip,uint32_t rgb,std::shared_ptr<Texture> t) override {
        glyphs.push_back({quads.size(),std::static_pointer_cast<Mask>(t)});
        quads.push_back({dst,clip,rgb,0,0});
    }
    void translucent(ct_rect r,uint32_t rgb,float radius,float opacity) override {
        quads.push_back({r,r,rgb,0,radius,1+uint32_t(opacity*255+.5f)});
    }
    void raster(ct_rect dst,SDL_Surface* s,float opacity) override {
        const size_t begin=rgba.size(), count=size_t(s->w)*s->h;
        checkRasterBudget(count);
        rgba.resize(begin+count);
        copyPixels(rgba.data()+begin,s);
        // A negative radius denotes an RGBA quad. The final word packs its source size.
        quads.push_back({dst,dst,uint32_t(opacity*255+.5f),uint32_t(begin),-1,
                         uint32_t(s->w)|(uint32_t(s->h)<<16)});
    }
    void cachedRaster(ct_rect dst,const std::shared_ptr<SDL_Surface>& s,float opacity) override {
        auto it=imageIndex.find(s.get());
        if (it==imageIndex.end()) {
            auto count=size_t(s->w)*s->h;
            checkRasterBudget(count);
            it=imageIndex.emplace(s.get(),uint32_t(imagesThisFrame.size())).first;
            imagesThisFrame.push_back(s);
            imageWords+=count;
        }
        quads.push_back({dst,dst,uint32_t(opacity*255+.5f),sharedBit|it->second,-1,
                         uint32_t(s->w)|(uint32_t(s->h)<<16)});
    }
    void probe(SDL_Rect r,int* result) override { area=r; ink=result; }

    void wait(FrameSlot& frame) {
        if (device->waitForFences(*frame.finished,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("Vulkan frame fence timeout");
    }
    void present() override {
        auto& frame=slots[current];
        wait(frame);
        for (int attempt=0;attempt<3;++attempt) {
            int w,h;
            if (!SDL_GetWindowSizeInPixels(window,&w,&h)) throw std::runtime_error(SDL_GetError());
            if (w<=0 || h<=0 || size[0]<=0 || size[1]<=0) return;
            vk::Extent2D requested(w,h);
            if ((dirty || requested!=lastSize) && !resize(requested)) return;
            try {
                auto [status,index]=device->acquireNextImageKHR(*chain,UINT64_MAX,*frame.acquired,{});
                dirty=status==vk::Result::eSuboptimalKHR;
                size_t start=0;
#ifdef TESSEL_TESTING
                batches=0;
#endif
                // Keep one acquired image across all batches. Only the first
                // submit consumes the acquire semaphore and only the last signals.
                for (;;) {
                    size_t end=uploadScene(frame,start);
                    bool last=end==quads.size();
                    record(frame,index,start,end);
                    vk::PipelineStageFlags stage=vk::PipelineStageFlagBits::eColorAttachmentOutput;
                    vk::SubmitInfo submit(start ? 0 : 1,&*frame.acquired,&stage,1,&frame.cmd,
                                          last ? 1 : 0,&*ready[index]);
                    device->resetFences(*frame.finished);
                    queue.submit(submit,*frame.finished);
                    initialized=true;
#ifdef TESSEL_TESTING
                    uploaded+=copies.size();
                    ++batches;
#endif
                    if (last) break;
                    wait(frame); // Reuse bounded staging, instance and command storage.
                    start=end;
                }
                if (ink) {
                    wait(frame);
                    auto p=static_cast<uint8_t*>(device->mapMemory(*pixels.memory,0,pixels.size));
                    *ink=0;
                    int red=format==vk::Format::eB8G8R8A8Unorm ? 2 : 0;
                    for (int i=0;i<area.w*area.h;++i) *ink+=p[4*i+red]<150;
#ifdef TESSEL_TESTING
                    partial=0;
                    for (int i=0;i<area.w*area.h;++i)
                        partial+=p[4*i+red]>20 && p[4*i+red]<240;
#endif
                    device->unmapMemory(*pixels.memory);
                }
                auto result=queue.presentKHR({1,&*ready[index],1,&*chain,&index});
                current=(current+1)%depth;
                dirty|=result==vk::Result::eSuboptimalKHR;
                return;
            } catch (const vk::OutOfDateKHRError&) {
                dirty=true;
                wait(frame);
            }
        }
        throw std::runtime_error("Vulkan swapchain repeatedly out of date");
    }
};
}
std::unique_ptr<Renderer> makeVulkan(SDL_Window* window,int side,uint32_t layers,uint64_t budget) {
    return std::make_unique<Vulkan>(window,side,layers,budget);
}

std::unique_ptr<Renderer> makeVulkan(SDL_Window* window) {
    unsigned mib=16;
    if (auto value=std::getenv("TESSEL_ATLAS_BUDGET_MIB")) {
        auto end=value+std::strlen(value);
        auto result=std::from_chars(value,end,mib);
        if (result.ec!=std::errc{} || result.ptr!=end || !mib || mib>256)
            throw std::invalid_argument("TESSEL_ATLAS_BUDGET_MIB must be an integer from 1 to 256");
    }
    return makeVulkan(window,1024,256,uint64_t(mib)<<20);
}
}
