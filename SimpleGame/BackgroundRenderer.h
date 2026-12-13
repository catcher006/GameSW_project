#pragma once
#include <cstddef>
#include <memory>
#include <string>

namespace CameraProjection { struct Camera; }
namespace DayLighting { struct State; }

namespace Background {
struct Space;
struct Appearance;
struct RenderMesh;
enum class RenderMode {Depth3D,Composition2D};
struct RendererConfig {
    std::string shaderDirectory="./Shaders";
    std::wstring assetRoot=L".";
    int sunShadowSize=2048,lampShadowSize=1024;
    float sunShadowHalfExtent=40.f,sunShadowDepth=60.f;
};
struct FrameOptions {
    RenderMode mode=RenderMode::Depth3D;
    bool shadows=true,lamps=true,reverseSubmission=false;
    bool surfaceResponse=true,microNormals=true;
    bool materialMaps=true;
    bool toneMap=false;
    bool antialias=false;
    bool resolveDepth=true;
    bool transparentBackground=false;
    bool groundLighting=false;
};
struct RendererStats {
    unsigned sceneRevision=0,geometryRevision=0,appearanceRevision=0;
    unsigned lampShadowPasses=0,painterCacheBuilds=0;
    std::size_t triangles=0;
    double painterPreparationMs=0;
};

// Initialize and use on the caller's current OpenGL context. No GLUT or input dependency.
class BackgroundRenderer {
public:
    BackgroundRenderer();
    ~BackgroundRenderer();
    BackgroundRenderer(const BackgroundRenderer&)=delete;
    BackgroundRenderer& operator=(const BackgroundRenderer&)=delete;
    void Initialize(int width,int height,const RendererConfig& config=RendererConfig{});
    void Shutdown() noexcept;
    bool IsInitialized() const;
    void Resize(int width,int height);
    void SetScene(const Space& space,const Appearance& appearance);
    void SetAppearance(const Appearance& appearance);
    // Also accepts diagnostic geometry; production callers normally use SetScene.
    void SetMesh(RenderMesh mesh,RenderMesh* previous=nullptr);
    static void ValidateMesh(const RenderMesh& mesh);
    // The CPU worker validates the staged mesh before handing it to OpenGL.
    void StageMesh(RenderMesh mesh);
    void AdvanceMeshUpload();
    bool IsStagedMeshUploaded() const;
    void CommitStagedMesh();
    void InvalidateShadows();
    void Render(const CameraProjection::Camera& camera,const DayLighting::State& lighting,
        const FrameOptions& options=FrameOptions{});
    // For the game renderer, which restores its own draw state before compositing.
    void RenderToTexture(const CameraProjection::Camera& camera,const DayLighting::State& lighting,
        const FrameOptions& options=FrameOptions{});
    void CompositeTo(unsigned targetFramebuffer,int width,int height);
    unsigned Framebuffer() const;
    unsigned ColorTexture() const;
    unsigned MaterialTexture() const;
    unsigned ReflectionTexture() const;
    unsigned GroundLightTexture() const;
    const RenderMesh& SceneMesh() const;
    RendererStats Stats() const;
private:
    void RenderFrame(const CameraProjection::Camera& camera,const DayLighting::State& lighting,
                     const FrameOptions& options,bool checkStages);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
