// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include "inputtransform.h"
#include "outputtransform.h"
#include <exception>
#include <regex>

#include "filmvizdirectopenclprocessor.h"

#include "filmdirectdata.h"
#include "filmpipeline.h"
#include "filmvizdirectkernelsource.h"
#include "filmvizdirectparams.h"
#include "filmvizofxlog.h"
#include "filmvizsplitcache.h"
#include "granularitymodel.h"
#include "negativeprofile.h"
#include "printprofile.h"
#include "runtimeprofiles.h"
#include "spatialresponsemodel.h"
#include "threading.h"

#define CL_TARGET_OPENCL_VERSION 120
#ifdef __APPLE__
#    include <OpenCL/opencl.h>
#else
#    include <CL/cl.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

void
replace_all(std::string& text, const std::string& from, const std::string& to)
{
    std::size_t position = 0;

    while ((position = text.find(from, position)) != std::string::npos) {
        text.replace(position, from.size(), to);
        position += to.size();
    }
}

void
replace_first(std::string& text, const std::string& from, const std::string& to)
{
    const std::size_t position = text.find(from);

    if (position != std::string::npos)
        text.replace(position, from.size(), to);
}

std::string
opencl_source()
{
    std::string source = kFilmvizDirectMetalKernelSource;

    replace_all(source, "#include <metal_stdlib>\nusing namespace metal;",
                "#pragma OPENCL EXTENSION cl_khr_fp64 : disable");
    replace_all(source, "device ", "__global ");
    replace_all(source, "constant ", "__constant ");
    replace_all(source, "thread ", "__private ");
    replace_all(source, "__constant DirectParams& p", "__constant DirectParams* p");
    replace_all(source, "p.", "p->");
    replace_first(source, "struct DirectParams\n{", "typedef struct DirectParams\n{");
    replace_first(source, "};", "} DirectParams;");
    replace_first(source, "struct SpatialParams\n{", "typedef struct SpatialParams\n{");
    replace_first(source, "};", "} SpatialParams;");
    replace_all(source, "__constant SpatialParams& p", "__constant SpatialParams* p");
    replace_all(source, "__constant SpatialParams& spatial", "__constant SpatialParams* spatial");
    replace_all(source, "spatial.", "spatial->");
    replace_all(source, "__private float3& x", "__private float3* x");
    replace_all(source, "x[r]=M[r][3]/M[r][r]", "(*x)[r]=M[r][3]/M[r][r]");
    replace_all(source, "solve3(A0,desired-p->calibration_zero_measured.xyz,delta)",
                "solve3(A0,desired-p->calibration_zero_measured.xyz,&delta)");
    replace_all(source, "solve3(A0,desired,delta)", "solve3(A0,desired,&delta)");
    replace_all(source, "solve3(normal,rhs,update)", "solve3(normal,rhs,&update)");
    replace_all(source, "solve3(M,rhs,step)", "solve3(M,rhs,&step)");
    replace_all(source, "solve3(M,right,step)", "solve3(M,right,&step)");
    replace_all(source, "abs(", "fabs(");
    // Split-cache kernels (compiled only with FILMVIZ_SPLIT_CACHE); absent from the exact kernels.
    replace_all(source, "__constant SplitCacheParams& split", "__constant SplitCacheParams* split");
    replace_all(source, "split.", "split->");

    for (int i = 0; i < 21; ++i) {
        replace_all(source, " [[buffer(" + std::to_string(i) + ")]]", "");
    }

    replace_all(source, ", uint2 gid [[thread_position_in_grid]]", "");
    replace_all(source, ",\n    uint2 gid [[thread_position_in_grid]]", "");
    replace_all(source, "kernel void filmviz_direct(", "__kernel void filmviz_direct(");
    replace_all(source, "kernel void filmviz_prepare_halation(", "__kernel void filmviz_prepare_halation(");
    replace_all(source, "kernel void filmviz_prepare_exposure(", "__kernel void filmviz_prepare_exposure(");
    replace_all(source, "kernel void filmviz_box_blur(", "__kernel void filmviz_box_blur(");
    replace_all(source, "kernel void filmviz_combine_halation(", "__kernel void filmviz_combine_halation(");
    replace_all(source, "kernel void filmviz_mtf(", "__kernel void filmviz_mtf(");
    replace_all(source, "kernel void filmviz_copy_dense(", "__kernel void filmviz_copy_dense(");
    replace_all(source, ")\n{\n    int x=p->render_x1",
                ")\n{\n    uint2 gid=(uint2)(get_global_id(0),get_global_id(1));\n    int x=p->render_x1");
    replace_all(source, ")\n{\n    if(gid.x",
                ")\n{\n    uint2 gid=(uint2)(get_global_id(0),get_global_id(1));\n    if(gid.x");
    replace_all(source, ")\n{\n    uint width=uint(p->render_x2",
                ")\n{\n    uint2 gid=(uint2)(get_global_id(0),get_global_id(1));\n    uint width=(uint)(p->render_x2");
    replace_all(source,
                "__global const float4* row = reinterpret_cast<__global const float4*>(bytes + uint(y-y1)*row_bytes);",
                "__global const float4* row = (__global const float4*)(bytes + (uint)(y-y1)*row_bytes);");
    replace_all(source, "__global float4* row = reinterpret_cast<__global float4*>(bytes + uint(y-y1)*row_bytes);",
                "__global float4* row = (__global float4*)(bytes + (uint)(y-y1)*row_bytes);");
    replace_all(source, "as_type<float>(h)", "as_float(h)");
    // Replace constructor tokens, not suffixes of identifiers such as
    // measure_print(...). Metal-style casts otherwise corrupt valid names.
    source = std::regex_replace(source, std::regex(R"(\b(float[234]|uint2|uint|int|float)\()"), "($1)(");

    return source;
}

std::string
opencl_error(const char* operation, cl_int code)
{
    return std::string(operation) + " failed with OpenCL error " + std::to_string(code);
}

cl_program
build_program(cl_context context, cl_device_id device, const char* options, std::string& error)
{
    const std::string source = opencl_source();
    const char* source_pointer = source.c_str();
    const std::size_t source_size = source.size();
    cl_int status = CL_SUCCESS;
    cl_program program = clCreateProgramWithSource(context, 1, &source_pointer, &source_size, &status);

    if (status == CL_SUCCESS)
        status = clBuildProgram(program, 1, &device, options, nullptr, nullptr);
    if (status != CL_SUCCESS) {
        std::string log;

        if (program) {
            std::size_t length = 0;

            clGetProgramBuildInfo(program, device, CL_PROGRAM_BUILD_LOG, 0, nullptr, &length);
            log.assign(length, '\0');
            if (length)
                clGetProgramBuildInfo(program, device, CL_PROGRAM_BUILD_LOG, length, log.data(), nullptr);
            clReleaseProgram(program);
        }
        error = opencl_error("clBuildProgram", status) + (log.empty() ? "" : "\n" + log);
        return nullptr;
    }
    return program;
}

struct OpenCLResources {
    cl_context context = nullptr;
    cl_device_id device = nullptr;
    cl_program program = nullptr;
    // Split cache (fast_playback): a second program built on first use from the same source with
    // FILMVIZ_SPLIT_CACHE defined, so the exact program is never affected.
    cl_program split_program = nullptr;
    bool split_attempted = false;
    std::mutex split_mutex;
    // Specialised programs keyed by split, grain mask, routes and prepared exposure: the same
    // source with those switches compiled in, as Metal does with function constants. A variant
    // that fails to build is recorded as null and the general program is used instead.
    std::map<std::string, cl_program> variants;
    std::mutex variant_mutex;
    std::array<cl_mem, 12> buffers = { { nullptr } };
    FilmDirectData data;
    SpatialResponseModel spatial_response;
    bool spatial_response_valid = false;

    ~OpenCLResources()
    {
        for (cl_mem buffer : buffers)
            if (buffer)
                clReleaseMemObject(buffer);
        if (program)
            clReleaseProgram(program);
        if (split_program)
            clReleaseProgram(split_program);
        for (auto& entry : variants)
            if (entry.second)
                clReleaseProgram(entry.second);
        if (context)
            clReleaseContext(context);
    }

    bool split_ready()
    {
        std::lock_guard<std::mutex> lock(split_mutex);

        if (!split_attempted) {
            std::string error;

            split_attempted = true;
            split_program = build_program(context, device, "-cl-std=CL1.2 -DFILMVIZ_SPLIT_CACHE", error);
            if (!split_program)
                FilmvizOfxLog::write("fast_playback_unavailable", error);
        }
        return split_program != nullptr;
    }

    cl_program variant(bool split, unsigned grain_mask, unsigned negative_route, unsigned print_route, bool prepared)
    {
        const std::string options = std::string("-cl-std=CL1.2") + (split ? " -DFILMVIZ_SPLIT_CACHE" : "")
                                    + " -DFILMVIZ_VARIANT_GRAIN=" + std::to_string(grain_mask)
                                    + "u -DFILMVIZ_VARIANT_NEGATIVE_ROUTE=" + std::to_string(negative_route)
                                    + "u -DFILMVIZ_VARIANT_PRINT_ROUTE=" + std::to_string(print_route)
                                    + "u -DFILMVIZ_VARIANT_PREPARED=" + (prepared ? "1u" : "0u");
        std::lock_guard<std::mutex> lock(variant_mutex);
        const auto found = variants.find(options);

        if (found != variants.end())
            return found->second;

        std::string error;
        cl_program value = build_program(context, device, options.c_str(), error);

        if (!value)
            FilmvizOfxLog::write("opencl_variant_unavailable", options + ": " + error);
        variants.emplace(options, value);
        return value;
    }
};

// Per-node split-cache tables, rebuilt when the stock pair, lens glass tone or push/pull changes.
struct OpenCLSplitTables {
    cl_context context = nullptr;
    cl_mem negative = nullptr, calibration = nullptr, print = nullptr, print_state = nullptr;
    std::size_t negative_bytes = 0, calibration_bytes = 0, print_bytes = 0, print_state_bytes = 0;
    std::string negative_key, calibration_key, print_key;
    FilmvizSplitCacheParams params;

    void reset()
    {
        for (cl_mem* buffer : { &negative, &calibration, &print, &print_state }) {
            if (*buffer)
                clReleaseMemObject(*buffer);
            *buffer = nullptr;
        }
        negative_bytes = calibration_bytes = print_bytes = print_state_bytes = 0;
        negative_key.clear();
        calibration_key.clear();
        print_key.clear();
        params = FilmvizSplitCacheParams();
        context = nullptr;
    }

    ~OpenCLSplitTables() { reset(); }
};

std::mutex gOpenCLCacheMutex;
std::unordered_map<std::string, std::weak_ptr<OpenCLResources>> gOpenCLCache;

std::string
profile_key(cl_context context, cl_device_id device, const FilmvizOfxRenderSettings& settings,
            const std::string& resources)
{
    std::ostringstream stream;

    stream << reinterpret_cast<std::uintptr_t>(context) << ':' << reinterpret_cast<std::uintptr_t>(device) << ':'
           << resources << ':' << settings.negative_profile << ':' << settings.print_profile;

    return stream.str();
}

cl_mem
make_buffer(cl_context context, const std::vector<float>& values, cl_int& status)
{
    if (values.empty()) {
        status = CL_INVALID_VALUE;
        return nullptr;
    }

    return clCreateBuffer(context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, values.size() * sizeof(float),
                          const_cast<float*>(values.data()), &status);
}

void
populate_params(FilmvizDirectParams& p, const FilmDirectData& data, const FilmvizOfxRenderSettings& settings,
                const NegativeProfileCatalog::Profile& negative_profile,
                const PrintProfileCatalog::Profile* print_profile, const FilmvizOfxOpenCLFrame& source,
                const FilmvizOfxOpenCLFrame& destination, int render_x1, int render_y1, int render_x2, int render_y2,
                double time)
{
    p.spectral_count = data.spectral_count;
    p.rgb2spec_resolution = data.rgb2spec_resolution;
    p.reserved_header[1] = negative_profile.monochrome ? (negative_profile.reversal ? 2u : 1u) : 0u;
    p.reserved_header[2] = settings.print_profile != "none" && print_profile->monochrome ? 1u : 0u;

    if (p.reserved_header[1] == 0u && settings.print_profile == "none")
        p.reserved_header[2] = negative_profile.reversal ? 3u : 2u;

    p.rgb2spec_forward_count = data.rgb2spec_forward_count;
    p.input_profile = 1;
    p.output_profile = settings.output_profile;
    p.source_x1 = source.x1;
    p.source_y1 = source.y1;
    p.source_x2 = source.x2;
    p.source_y2 = source.y2;
    p.destination_x1 = destination.x1;
    p.destination_y1 = destination.y1;
    p.destination_x2 = destination.x2;
    p.destination_y2 = destination.y2;
    p.render_x1 = render_x1;
    p.render_y1 = render_y1;
    p.render_x2 = render_x2;
    p.render_y2 = render_y2;
    p.source_row_bytes = static_cast<std::uint32_t>(source.row_bytes);
    p.destination_row_bytes = static_cast<std::uint32_t>(destination.row_bytes);
    p.exposure_stops = settings.exposure_stops;
    p.negative_flash_percent = settings.negative_flash_percent;
    p.print_flash_percent = settings.print_flash_percent;
    p.push_pull_stops = settings.push_pull_stops;
    p.color_density = settings.color_density;
    p.color_depth = settings.color_depth;
    p.response_response_amount = settings.color_response.response_amount;
    p.response_chroma_compression = settings.color_response.chroma_compression;
    p.response_chroma_knee = settings.color_response.chroma_knee;
    p.response_density_center = settings.color_response.density_center;
    p.response_density_width = settings.color_response.density_width;
    p.response_warm_protection = settings.color_response.warm_protection;
    p.response_warm_hue_center = settings.color_response.warm_hue_center;
    p.response_warm_hue_width = settings.color_response.warm_hue_width;
    p.response_warm_hue_shift = settings.color_response.warm_hue_shift;
    p.reserved_response[0] = settings.lens.enabled ? settings.lens.glass_tone : 0.0f;

    p.negative_bleach_bypass = settings.negative_bleach_bypass;
    p.print_bleach_bypass = settings.print_bleach_bypass;
    p.printer_light_red = settings.printer_light_red;
    p.printer_light_green = settings.printer_light_green;
    p.printer_light_blue = settings.printer_light_blue;
    p.printer_light_master = settings.printer_light_master;
    p.middle_gray = settings.middle_gray;
    p.printer_temperature = settings.printer_temperature;
    p.wavelength_min_nm = data.wavelength_min_nm;
    p.wavelength_step_nm = data.wavelength_step_nm;
    p.granularity_count = static_cast<std::uint32_t>(data.negative_granularity_samples.size() / 4u);
    p.frame_seed = settings.grain_seed ^ static_cast<std::uint32_t>(std::llround(time * 1000.0));
    p.grain_enabled = settings.grain_enabled ? 1u : 0u;
    p.negative_grain = settings.negative_grain;
    p.print_grain = settings.print_grain;
    p.grain_size = GranularityModel::grain_size_pixels(settings.grain_size, source.x2 - source.x1,
                                                       settings.image_width_mm);
    p.grain_chroma = settings.grain_chroma;

    const auto grain_texture = GranularityModel::texture(p.grain_size, static_cast<float>(source.x2 - source.x1)
                                                                           / settings.image_width_mm);

    p.grain_tonal_enabled = settings.grain_tonal_enabled ? 1u : 0u;
    p.grain_shadows = settings.grain_shadows;
    p.grain_midtones = settings.grain_midtones;
    p.grain_highlights = settings.grain_highlights;
    p.grain_reference_aperture_pixels = grain_texture.aperture_pixels;
    p.negative_zero_stop_log_exposure = negative_profile.zero_stop_log_exposure;
    p.granularity_density_min = data.granularity_density_min;
    p.granularity_density_max = data.granularity_density_max;

    auto copy3 = [](float* destination_values, const std::array<float, 3>& source_values) {
        for (int i = 0; i < 3; ++i)
            destination_values[i] = source_values[i];
    };

    copy3(p.reference_negative_exposure, data.reference_negative_exposure);
    copy3(p.reference_negative_density, data.reference_negative_density);
    copy3(p.minimum_negative_coordinate, data.minimum_negative_coordinate);
    copy3(p.neutral_negative_increment, data.neutral_negative_increment);
    p.print_coordinate_count = data.print_coordinate_count;
    copy3(p.calibration_zero_target, data.calibration_zero_target);
    copy3(p.calibration_zero_measured, data.calibration_zero_measured);
    copy3(p.calibration_minimum_status_m, data.calibration_minimum_status_m);
    copy3(p.print_target_log_exposure, data.print_target_log_exposure);

    for (int i = 0; i < 3; ++i) {
        p.calibration_jacobian_0[i] = data.calibration_zero_jacobian[i];
        p.calibration_jacobian_1[i] = data.calibration_zero_jacobian[3 + i];
        p.calibration_jacobian_2[i] = data.calibration_zero_jacobian[6 + i];
    }

    const auto& negative = data.negative_characteristic;
    const auto& print = data.print_characteristic;

    p.curve_negative_01[0] = negative[0].offset;
    p.curve_negative_01[1] = negative[0].count;
    p.curve_negative_01[2] = negative[1].offset;
    p.curve_negative_01[3] = negative[1].count;
    p.curve_negative_2_print_0[0] = negative[2].offset;
    p.curve_negative_2_print_0[1] = negative[2].count;
    p.curve_negative_2_print_0[2] = print[0].offset;
    p.curve_negative_2_print_0[3] = print[0].count;
    p.curve_print_12[0] = print[1].offset;
    p.curve_print_12[1] = print[1].count;
    p.curve_print_12[2] = print[2].offset;
    p.curve_print_12[3] = print[2].count;
}

}  // namespace

/**
 * Per-processor OpenCL objects reused across frames: kernels (per program and name) and
 * device-only work buffers (per allocation slot within a render). Reuse is ordered by
 * waiting on the previous frame's completion marker before the next frame enqueues work,
 * so a buffer is never rewritten while an earlier frame can still read it.
 */
struct OpenCLFrameCache {
    struct Kernel {
        cl_program program = nullptr;
        std::string name;
        cl_kernel kernel = nullptr;
    };
    struct Buffer {
        cl_mem buffer = nullptr;
        std::size_t bytes = 0;
    };

    cl_context context = nullptr;
    const OpenCLResources* resources = nullptr;
    std::vector<Kernel> kernels;
    std::vector<Buffer> buffers;
    Buffer input;
    cl_event previous_frame = nullptr;

    void wait_previous()
    {
        if (previous_frame) {
            clWaitForEvents(1, &previous_frame);
            clReleaseEvent(previous_frame);
            previous_frame = nullptr;
        }
    }
    void release_kernels()
    {
        for (auto& entry : kernels)
            if (entry.kernel)
                clReleaseKernel(entry.kernel);
        kernels.clear();
    }
    void release_buffers()
    {
        for (auto& entry : buffers)
            if (entry.buffer)
                clReleaseMemObject(entry.buffer);
        buffers.clear();
        if (input.buffer)
            clReleaseMemObject(input.buffer);
        input = Buffer();
    }
    void reset()
    {
        wait_previous();
        release_kernels();
        release_buffers();
        context = nullptr;
        resources = nullptr;
    }
    ~OpenCLFrameCache() { reset(); }
};

/**
 * Applies a per-pixel colour transform to row bands on worker threads. The transforms are
 * pixel-local (OCIO CPU processors are thread-safe), so the result is identical to one call.
 */
template<typename Apply>
void
apply_row_bands(float* pixels, std::size_t width, std::size_t height, std::size_t row_bytes, const Apply& apply)
{
    const int workers = FilmvizThreading::effective_thread_count(static_cast<int>((height + 63u) / 64u));

    if (workers <= 1) {
        apply(pixels, width, height);
        return;
    }

    const std::size_t band = (height + static_cast<std::size_t>(workers) - 1u) / static_cast<std::size_t>(workers);
    std::vector<std::thread> threads;
    std::vector<std::exception_ptr> failures(static_cast<std::size_t>(workers));

    threads.reserve(static_cast<std::size_t>(workers));
    for (int worker = 0; worker < workers; ++worker) {
        const std::size_t y = static_cast<std::size_t>(worker) * band;

        if (y >= height)
            break;
        threads.emplace_back([&, worker, y]() {
            try {
                apply(reinterpret_cast<float*>(reinterpret_cast<char*>(pixels) + y * row_bytes), width,
                      std::min(band, height - y));
            } catch (...) {
                failures[static_cast<std::size_t>(worker)] = std::current_exception();
            }
        });
    }
    for (auto& thread : threads)
        thread.join();
    for (const auto& failure : failures)
        if (failure)
            std::rethrow_exception(failure);
}

struct FilmvizDirectOpenCLProcessor::Impl {
    unsigned diagnostic_stage = 0;
    const NegativeProfileCatalog::Profile* negative_profile = nullptr;
    const PrintProfileCatalog::Profile* print_profile = nullptr;
    std::unique_ptr<InputTransform> input_transform;
    std::string input_key;
    std::unique_ptr<OutputTransform> output_transform;
    std::string output_key;
    std::shared_ptr<OpenCLResources> resources;
    std::string profile_key;
    OpenCLSplitTables split;
    OpenCLFrameCache cache;
    std::mutex render_mutex;
};

FilmvizDirectOpenCLProcessor::FilmvizDirectOpenCLProcessor()
    : impl_(new Impl)
{}

FilmvizDirectOpenCLProcessor::~FilmvizDirectOpenCLProcessor() = default;
void
FilmvizDirectOpenCLProcessor::set_diagnostic_stage(unsigned stage)
{
    impl_->diagnostic_stage = stage <= 5 ? stage : 0;
}

bool
FilmvizDirectOpenCLProcessor::configure(const FilmvizOfxRenderSettings& settings,
                                        const std::string& resources_directory, void* command_queue, std::string& error)
{
    error.clear();

    if (!LensModel::valid(settings.lens)) {
        error = "invalid lens settings";
        return false;
    }

    if (!std::isfinite(settings.grain_size) || settings.grain_size <= 0.0f || !std::isfinite(settings.image_width_mm)
        || settings.image_width_mm <= 0.0f || !std::isfinite(settings.negative_grain) || settings.negative_grain < 0.0f
        || !std::isfinite(settings.print_grain) || settings.print_grain < 0.0f || !std::isfinite(settings.grain_chroma)
        || settings.grain_chroma < 0.0f) {
        error = "Invalid grain settings";
        return false;
    }

    if (!FilmColorResponse::valid_tuning(settings.color_response)) {
        error = "Invalid color response tuning";
        return false;
    }

    try {
        impl_->negative_profile = NegativeProfileCatalog::find(settings.negative_profile, resources_directory);
        impl_->print_profile = settings.print_profile == "none"
                                   ? nullptr
                                   : PrintProfileCatalog::find(settings.print_profile, resources_directory);

        if (!impl_->negative_profile || !impl_->negative_profile->renderable
            || (settings.print_profile != "none" && (!impl_->print_profile || !impl_->print_profile->renderable))) {
            error = "Selected profile has no renderer policy; inspect the native inventory for details";
            return false;
        }

        if (impl_->negative_profile->reversal
            && (settings.print_profile != "none" || settings.push_pull_stops != 0
                || settings.negative_bleach_bypass != 0)) {
            error = "Reversal requires no print and does not use negative push/pull or bleach models";
            return false;
        }

        if ((settings.negative_mtf_amount > 0 && !impl_->negative_profile->mtf_available)
            || (settings.print_mtf_amount > 0 && impl_->print_profile && !impl_->print_profile->mtf_available)) {
            error = "MTF is not measured for the selected stock; CTF is not substituted";
            return false;
        }

        if (settings.grain_enabled
            && ((settings.negative_grain > 0 && !impl_->negative_profile->grain_available)
                || (settings.print_grain > 0 && impl_->print_profile && !impl_->print_profile->grain_available))) {
            error = "Requested grain has no assigned native measurements; disable that grain stage";
            return false;
        }

        const std::string output_key = resources_directory + ':' + std::to_string(settings.output_profile);

        if (!impl_->output_transform || impl_->output_key != output_key) {
            impl_->output_transform
                = std::make_unique<OutputTransform>(static_cast<OutputTransform::Encoding>(settings.output_profile),
                                                    resources_directory);
            impl_->output_key = output_key;
        }

        const std::string input_key = resources_directory + ':' + std::to_string(settings.input_profile);

        if (!impl_->input_transform || impl_->input_key != input_key) {
            impl_->input_transform
                = std::make_unique<InputTransform>(static_cast<InputTransform::Encoding>(settings.input_profile),
                                                   resources_directory);
            impl_->input_key = input_key;
        }
    } catch (const std::exception& exception) {
        error = std::string("OCIO colour transform: ") + exception.what();

        return false;
    }

    cl_command_queue queue = reinterpret_cast<cl_command_queue>(command_queue);

    if (!queue) {
        error = "OpenCL command queue is unavailable";
        return false;
    }

    cl_context context = nullptr;
    cl_device_id device = nullptr;
    cl_int status = clGetCommandQueueInfo(queue, CL_QUEUE_CONTEXT, sizeof(context), &context, nullptr);

    if (status == CL_SUCCESS)
        status = clGetCommandQueueInfo(queue, CL_QUEUE_DEVICE, sizeof(device), &device, nullptr);
    if (status != CL_SUCCESS || !context || !device) {
        error = opencl_error("clGetCommandQueueInfo", status);
        return false;
    }

    const auto fingerprint = RuntimeProfiles::fingerprint(resources_directory, settings.negative_profile,
                                                          settings.print_profile);

    if (fingerprint.empty()) {
        error = "native profile catalog/package missing or invalid";
        return false;
    }

    const std::string key = profile_key(context, device, settings, resources_directory) + ":" + fingerprint;

    if (impl_->resources && impl_->profile_key == key)
        return true;

    {
        std::lock_guard<std::mutex> lock(gOpenCLCacheMutex);
        auto found = gOpenCLCache.find(key);

        if (found != gOpenCLCache.end()) {
            impl_->resources = found->second.lock();

            if (impl_->resources) {
                impl_->profile_key = key;
                return true;
            }
        }
    }

    FilmPipeline::Settings pipeline_settings;

    pipeline_settings.resources_directory = resources_directory;
    pipeline_settings.negative_profile = settings.negative_profile;
    pipeline_settings.print_profile = settings.print_profile;

    FilmPipeline pipeline;
    auto shared = std::make_shared<OpenCLResources>();

    if (!pipeline.initialize(pipeline_settings) || !pipeline.direct_data(shared->data)) {
        error = pipeline.error().empty() ? "could not export Filmviz direct data" : pipeline.error();
        return false;
    }

    shared->spatial_response_valid = pipeline.spatial_response(shared->spatial_response);
    status = clRetainContext(context);

    if (status != CL_SUCCESS) {
        error = opencl_error("clRetainContext", status);
        return false;
    }

    shared->context = context;
    shared->device = device;

    shared->program = build_program(context, device, "-cl-std=CL1.2", error);

    if (!shared->program)
        return false;

    const std::array<const std::vector<float>*, 12> values
        = { { &shared->data.negative_exposure_samples, &shared->data.negative_density_samples,
              &shared->data.status_m_samples, &shared->data.print_exposure_samples, &shared->data.print_density_samples,
              &shared->data.viewer_ap0_samples, &shared->data.characteristic_points, &shared->data.rgb2spec_scale,
              &shared->data.rgb2spec_data, &shared->data.rgb2spec_forward, &shared->data.negative_granularity_samples,
              &shared->data.print_granularity_samples } };

    for (std::size_t i = 0; i < values.size(); ++i) {
        shared->buffers[i] = make_buffer(context, *values[i], status);

        if (status != CL_SUCCESS) {
            error = opencl_error("clCreateBuffer", status);
            return false;
        }
    }

    impl_->resources = shared;
    impl_->profile_key = key;
    {
        std::lock_guard<std::mutex> lock(gOpenCLCacheMutex);
        gOpenCLCache[key] = shared;
    }

    return true;
}

bool
FilmvizDirectOpenCLProcessor::render(const FilmvizOfxRenderSettings& settings, void* command_queue,
                                     const FilmvizOfxOpenCLFrame& source, const FilmvizOfxOpenCLFrame& destination,
                                     int render_x1, int render_y1, int render_x2, int render_y2, double time,
                                     std::string& error)
{
    error.clear();

    if (!impl_->resources || !command_queue || !source.buffer || !destination.buffer) {
        error = "Filmviz direct OpenCL processor is not configured";
        return false;
    }

    render_x1 = std::max(render_x1, destination.x1);
    render_y1 = std::max(render_y1, destination.y1);
    render_x2 = std::min(render_x2, destination.x2);
    render_y2 = std::min(render_y2, destination.y2);

    if (render_x1 >= render_x2 || render_y1 >= render_y2)
        return true;

    std::lock_guard<std::mutex> lock(impl_->render_mutex);

    cl_int status = CL_SUCCESS;
    cl_command_queue queue = reinterpret_cast<cl_command_queue>(command_queue);
    cl_context context = impl_->resources->context;

    FilmvizDirectParams params;

    populate_params(params, impl_->resources->data, settings, *impl_->negative_profile, impl_->print_profile, source,
                    destination, render_x1, render_y1, render_x2, render_y2, time);
    params.reserved_response[1] = static_cast<float>(impl_->diagnostic_stage);
    cl_mem source_buffer = reinterpret_cast<cl_mem>(source.buffer);
    cl_mem destination_buffer = reinterpret_cast<cl_mem>(destination.buffer);
    OpenCLFrameCache& cache = impl_->cache;

    // Reused buffers may still be read by the previous frame, possibly on another queue.
    cache.wait_previous();
    if (cache.context != context) {
        cache.reset();
        cache.context = context;
    }
    if (cache.resources != impl_->resources.get()) {
        cache.release_kernels();
        cache.resources = impl_->resources.get();
    }

    // Every return path marks the end of this frame's work for the next frame to wait on.
    struct FrameMarker {
        cl_command_queue queue;
        cl_event& event;
        ~FrameMarker() { clEnqueueMarkerWithWaitList(queue, 0, nullptr, &event); }
    } frame_marker { queue, cache.previous_frame };

    const bool use_halation = settings.halation_enabled && settings.halation_strength > 0.0f
                              && settings.halation_radius > 0.0f;
    const float print_mtf_amount = settings.print_profile == "none" ? 0.0f : settings.print_mtf_amount;
    const bool use_mtf = settings.negative_mtf_amount > 0.0f || print_mtf_amount > 0.0f;
    const bool use_grain = settings.grain_enabled && (settings.negative_grain > 0.0f || settings.print_grain > 0.0f);

    if (use_mtf && !impl_->resources->spatial_response_valid) {
        error = "Filmviz measured MTF response is unavailable";
        return false;
    }

    const std::size_t source_width = source.x2 - source.x1, source_height = source.y2 - source.y1;
    const std::size_t render_width = render_x2 - render_x1, render_height = render_y2 - render_y1;
    std::vector<cl_mem> temporary_buffers;
    std::size_t work_slot = 0;
    // Device-only work buffers are reused by allocation order; their contents are never
    // assumed, matching freshly created buffers.
    auto make_temporary = [&](std::size_t bytes) -> cl_mem {
        if (work_slot == cache.buffers.size())
            cache.buffers.emplace_back();

        auto& slot = cache.buffers[work_slot++];

        if (!slot.buffer || slot.bytes < bytes) {
            if (slot.buffer)
                clReleaseMemObject(slot.buffer);
            slot.buffer = clCreateBuffer(context, CL_MEM_READ_WRITE, bytes, nullptr, &status);
            slot.bytes = slot.buffer ? bytes : 0;
        }
        return slot.buffer;
    };

    auto make_constant = [&](const void* value, std::size_t bytes) {
        cl_mem result = clCreateBuffer(context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, bytes,
                                       const_cast<void*>(value), &status);

        if (result)
            temporary_buffers.push_back(result);
        return result;
    };

    cl_program program = impl_->resources->program;
    auto make_kernel = [&](const char* name) -> cl_kernel {
        for (const auto& entry : cache.kernels)
            if (entry.program == program && entry.name == name)
                return entry.kernel;

        cl_kernel value = clCreateKernel(program, name, &status);

        if (value)
            cache.kernels.push_back({ program, name, value });
        return value;
    };

    auto enqueue = [&](cl_kernel kernel, std::size_t width, std::size_t height) {
        const std::size_t global[2] = { width, height };

        if (status == CL_SUCCESS)
            status = clEnqueueNDRangeKernel(queue, kernel, 2, nullptr, global, nullptr, 0, nullptr, nullptr);
    };
    auto enqueue_slab = [&](cl_kernel kernel, std::size_t width, std::size_t height, std::size_t depth) {
        const std::size_t global[3] = { width, height, depth };

        if (status == CL_SUCCESS)
            status = clEnqueueNDRangeKernel(queue, kernel, 3, nullptr, global, nullptr, 0, nullptr, nullptr);
    };
    auto set_args = [&](cl_kernel kernel, std::initializer_list<std::pair<cl_uint, const cl_mem*>> args) {
        for (const auto& arg : args)
            if (status == CL_SUCCESS)
                status = clSetKernelArg(kernel, arg.first, sizeof(cl_mem), arg.second);
    };
    // Download and convert once; all spectral kernels consume AP0 from here.
    std::size_t input_bytes = 0;

    status = clGetMemObjectInfo(source_buffer, CL_MEM_SIZE, sizeof(input_bytes), &input_bytes, nullptr);

    if (status != CL_SUCCESS) {
        error = opencl_error("OCIO input size", status);
        return false;
    }

    // The host's source buffer is copied on the device into a host-mappable staging buffer,
    // converted in place on the CPU and unmapped; the kernels then read the staging buffer.
    if (!cache.input.buffer || cache.input.bytes < input_bytes) {
        if (cache.input.buffer)
            clReleaseMemObject(cache.input.buffer);
        cache.input.buffer = clCreateBuffer(context, CL_MEM_READ_WRITE | CL_MEM_ALLOC_HOST_PTR, input_bytes, nullptr,
                                            &status);
        cache.input.bytes = cache.input.buffer ? input_bytes : 0;
    }
    if (status == CL_SUCCESS)
        status = clEnqueueCopyBuffer(queue, source_buffer, cache.input.buffer, 0, 0, input_bytes, 0, nullptr, nullptr);

    void* mapped_input = status == CL_SUCCESS
                             ? clEnqueueMapBuffer(queue, cache.input.buffer, CL_TRUE, CL_MAP_READ | CL_MAP_WRITE, 0,
                                                  input_bytes, 0, nullptr, nullptr, &status)
                             : nullptr;

    if (status != CL_SUCCESS || !mapped_input) {
        error = opencl_error("OCIO input download", status);
        return false;
    }

    std::string input_error;

    try {
        float* input_pixels = static_cast<float*>(mapped_input);

        apply_row_bands(input_pixels, source_width, source_height, source.row_bytes,
                        [&](float* rows, std::size_t width, std::size_t height) {
                            impl_->input_transform->apply_rgba(rows, static_cast<int>(width), static_cast<int>(height),
                                                               source.row_bytes);
                        });

        LensModel::Workspace lens_workspace;

        LensModel::apply_rgba(input_pixels, static_cast<int>(source_width), static_cast<int>(source_height),
                              source.row_bytes, settings.lens, lens_workspace);
    } catch (const std::exception& exception) {
        input_error = exception.what();
    }

    status = clEnqueueUnmapMemObject(queue, cache.input.buffer, mapped_input, 0, nullptr, nullptr);
    if (!input_error.empty()) {
        error = input_error;
        return false;
    }
    if (status != CL_SUCCESS) {
        error = opencl_error("OCIO input upload", status);
        return false;
    }
    source_buffer = cache.input.buffer;

    // Split cache: (re)build the per-stock tables on the GPU when their inputs change.
    const bool split = settings.fast_playback && impl_->diagnostic_stage == 0 && impl_->resources->split_ready();
    // Compile out the routes and grain passes this frame does not use (Metal function constants).
    const unsigned grain_mask = settings.grain_enabled ? (settings.negative_grain > 0.0f ? 1u : 0u)
                                                             | (settings.print_grain > 0.0f ? 2u : 0u)
                                                       : 0u;
    cl_program variant = impl_->resources->variant(split, grain_mask, params.reserved_header[1],
                                                   params.reserved_header[2], split || use_halation);

    program = variant ? variant : split ? impl_->resources->split_program : impl_->resources->program;
    OpenCLSplitTables& tables = impl_->split;
    cl_mem split_buffer = nullptr;

    if (split) {
        if (tables.context != context) {
            tables.reset();
            tables.context = context;
        }

        FilmvizSplitCacheParams& sp = tables.params;
        const auto& data = impl_->resources->data;
        auto& buffers = impl_->resources->buffers;
        auto allocate = [&](cl_mem& buffer, std::size_t& capacity, std::size_t bytes) {
            if (buffer && capacity >= bytes)
                return true;
            if (buffer)
                clReleaseMemObject(buffer);
            buffer = clCreateBuffer(context, CL_MEM_READ_WRITE, bytes, nullptr, &status);
            capacity = buffer ? bytes : 0;
            return buffer != nullptr;
        };
        cl_mem build_params = make_constant(&params, sizeof(params));
        // Tables are built in slabs of rows (2D) or slices (3D), each flushed separately, so no
        // single GPU submission runs long. print_info.y carries the slab's first row/slice; a
        // nonzero iteration_chunk also runs the print solve in resumable passes (print_info.z/w).
        // A 2D build (cube false) enqueues width x rows; width 0 means a square size x size table.
        auto build_slabs = [&](cl_kernel kernel, cl_uint split_arg, std::size_t size, std::size_t width, bool cube,
                               std::size_t slab, std::size_t iteration_chunk) {
            const std::size_t iterations = iteration_chunk ? kFilmvizSplitPrintIterations : 1;
            const std::size_t chunk = iteration_chunk ? iteration_chunk : 1;
            for (std::size_t start = 0; start < size && status == CL_SUCCESS; start += slab)
            for (std::size_t iteration = 0; iteration < iterations && status == CL_SUCCESS; iteration += chunk) {
                const std::size_t count = std::min(slab, size - start);
                sp.print_info[1] = static_cast<std::uint32_t>(start);
                sp.print_info[2] = iteration_chunk ? static_cast<std::uint32_t>(iteration) : 0u;
                sp.print_info[3]
                    = iteration_chunk ? static_cast<std::uint32_t>(std::min(iteration + chunk, iterations)) : 0u;

                cl_mem slab_params = make_constant(&sp, sizeof(sp));

                if (status == CL_SUCCESS)
                    status = clSetKernelArg(kernel, split_arg, sizeof(cl_mem), &slab_params);
                if (cube)
                    enqueue_slab(kernel, size, size, count);
                else
                    enqueue(kernel, width ? width : size, count);
                if (status == CL_SUCCESS)
                    status = clFlush(queue);
            }
            sp.print_info[1] = sp.print_info[2] = sp.print_info[3] = 0;
        };
        std::uint32_t glass_bits = 0;

        std::memcpy(&glass_bits, &params.reserved_response[0], sizeof(glass_bits));

        const std::string negative_key = impl_->profile_key + "|glass=" + std::to_string(glass_bits);

        if (negative_key != tables.negative_key) {
            const std::size_t n = kFilmvizSplitNegativeSize;

            tables.negative_key.clear();
            filmviz_split_negative_domain(sp);
            if (!allocate(tables.negative, tables.negative_bytes, n * n * 3u * sizeof(float))) {
                error = "could not allocate Filmviz split-cache negative table";
                return false;
            }

            cl_kernel build = make_kernel("filmviz_split_build_negative");

            set_args(build, { { 0, &tables.negative },
                              { 1, &buffers[0] },
                              { 2, &buffers[7] },
                              { 3, &buffers[8] },
                              { 4, &buffers[9] },
                              { 5, &build_params } });
            build_slabs(build, 6, n, 0, false, kFilmvizSplitNegativeSlab, 0);
            if (status == CL_SUCCESS)
                tables.negative_key = negative_key;
        }

        // Density calibration is only used by colour negatives; its cube spans the negative
        // characteristic curves after push/pull contrast about the reference density.
        const bool calibrated = !impl_->negative_profile->monochrome;
        const std::string calibration_key
            = calibrated ? impl_->profile_key + "|push=" + std::to_string(settings.push_pull_stops) : "none";

        if (calibration_key != tables.calibration_key) {
            tables.calibration_key.clear();
            sp.calibration_size = 0;
            if (calibrated) {
                const std::size_t n = kFilmvizSplitCalibrationSize;

                filmviz_split_calibration_domain(data, settings.push_pull_stops, sp);
                if (!allocate(tables.calibration, tables.calibration_bytes, n * n * n * 3u * sizeof(float))) {
                    error = "could not allocate Filmviz split-cache calibration table";
                    return false;
                }

                cl_kernel build = make_kernel("filmviz_split_build_calibration");

                set_args(build,
                         { { 0, &tables.calibration }, { 1, &buffers[1] }, { 2, &buffers[2] }, { 3, &build_params } });
                build_slabs(build, 4, n * n, n, false, kFilmvizSplitCalibrationSlab, 0);
            }
            if (status == CL_SUCCESS)
                tables.calibration_key = calibration_key;
        }

        // Status-A print coordinate calibration (2393/5386) depends only on the print stock; its cube
        // spans the three print characteristic curves. Reversal stocks keep their grain-pass solve exact.
        const bool print_coordinates = data.print_coordinate_count > 0 && settings.print_profile != "none"
                                       && !impl_->negative_profile->reversal;
        const std::string print_key = print_coordinates ? impl_->profile_key : "none";

        if (print_key != tables.print_key) {
            tables.print_key.clear();
            sp.print_info[0] = 0;
            if (print_coordinates) {
                const std::size_t n = kFilmvizSplitPrintSize;

                filmviz_split_print_domain(data, sp);
                if (!allocate(tables.print, tables.print_bytes, n * n * n * 3u * sizeof(float))
                    || !allocate(tables.print_state, tables.print_state_bytes, n * n * n * 4u * sizeof(float))) {
                    error = "could not allocate Filmviz split-cache print table";
                    return false;
                }

                cl_kernel build = make_kernel("filmviz_split_build_print");

                set_args(build, { { 0, &tables.print }, { 1, &buffers[4] }, { 2, &build_params },
                                  { 4, &tables.print_state } });
                build_slabs(build, 3, n, 0, true, kFilmvizSplitPrintSlab, kFilmvizSplitPrintIterationChunk);
            }
            if (status == CL_SUCCESS)
                tables.print_key = print_key;
        }

        split_buffer = make_constant(&sp, sizeof(sp));
        if (status != CL_SUCCESS) {
            error = opencl_error("Filmviz split-cache tables", status);
            return false;
        }
    }

    // Tables are always bound for the split-cache kernels; unused ones are never read.
    cl_mem split_calibration = tables.calibration ? tables.calibration : tables.negative;
    cl_mem split_print = tables.print ? tables.print : tables.negative;
    cl_mem prepared = source_buffer, highlight = nullptr, near_a = nullptr, near_b = nullptr, far_a = nullptr,
           far_b = nullptr;

    FilmvizDirectSpatialParams spatial;

    if (split && !use_halation) {
        const std::size_t bytes = source_width * source_height * sizeof(float) * 4u;

        prepared = make_temporary(bytes);
        spatial.width = static_cast<std::uint32_t>(source_width);
        spatial.height = static_cast<std::uint32_t>(source_height);

        cl_mem params_buffer = make_constant(&params, sizeof(params));
        cl_mem spatial_buffer = make_constant(&spatial, sizeof(spatial));
        cl_kernel prepare = make_kernel("filmviz_prepare_exposure");

        set_args(prepare, { { 0, &source_buffer },
                            { 1, &prepared },
                            { 2, &impl_->resources->buffers[0] },
                            { 3, &impl_->resources->buffers[7] },
                            { 4, &impl_->resources->buffers[8] },
                            { 5, &impl_->resources->buffers[9] },
                            { 6, &params_buffer },
                            { 7, &spatial_buffer },
                            { 8, &tables.negative },
                            { 9, &split_buffer } });
        enqueue(prepare, source_width, source_height);
        params.reserved_header[0] = 2u;
    }

    if (use_halation) {
        const std::size_t bytes = source_width * source_height * sizeof(float) * 4u;

        prepared = make_temporary(bytes);
        highlight = make_temporary(bytes);
        near_a = make_temporary(bytes);
        near_b = make_temporary(bytes);
        far_a = make_temporary(bytes);
        far_b = make_temporary(bytes);
        spatial.width = static_cast<std::uint32_t>(source_width);
        spatial.height = static_cast<std::uint32_t>(source_height);
        spatial.strength = settings.halation_strength;
        spatial.threshold = settings.halation_threshold;
        cl_mem params_buffer = make_constant(&params, sizeof(params));
        cl_mem spatial_buffer = make_constant(&spatial, sizeof(spatial));
        cl_kernel prepare = make_kernel("filmviz_prepare_halation");

        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 0, sizeof(source_buffer), &source_buffer);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 1, sizeof(prepared), &prepared);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 2, sizeof(highlight), &highlight);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 3, sizeof(cl_mem), &impl_->resources->buffers[0]);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 4, sizeof(cl_mem), &impl_->resources->buffers[7]);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 5, sizeof(cl_mem), &impl_->resources->buffers[8]);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 6, sizeof(cl_mem), &impl_->resources->buffers[9]);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 7, sizeof(params_buffer), &params_buffer);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(prepare, 8, sizeof(spatial_buffer), &spatial_buffer);
        if (split)
            set_args(prepare, { { 9, &tables.negative }, { 10, &split_buffer } });

        enqueue(prepare, source_width, source_height);
        cl_kernel blur = make_kernel("filmviz_box_blur");

        auto blur_three = [&](cl_mem initial, cl_mem a, cl_mem b, int radius) {
            spatial.radius = static_cast<std::uint32_t>(radius);

            for (int pass = 0; pass < 3 && status == CL_SUCCESS; ++pass) {
                cl_mem input = pass == 0 ? initial : a;
                spatial.horizontal = 1;
                cl_mem sb = make_constant(&spatial, sizeof(spatial));
                status = clSetKernelArg(blur, 0, sizeof(input), &input);
                if (status == CL_SUCCESS)
                    status = clSetKernelArg(blur, 1, sizeof(b), &b);

                if (status == CL_SUCCESS)
                    status = clSetKernelArg(blur, 2, sizeof(sb), &sb);
                enqueue(blur, source_width, source_height);

                spatial.horizontal = 0;
                sb = make_constant(&spatial, sizeof(spatial));

                if (status == CL_SUCCESS)
                    status = clSetKernelArg(blur, 0, sizeof(b), &b);
                if (status == CL_SUCCESS)
                    status = clSetKernelArg(blur, 1, sizeof(a), &a);
                if (status == CL_SUCCESS)
                    status = clSetKernelArg(blur, 2, sizeof(sb), &sb);
                enqueue(blur, source_width, source_height);
            }
        };

        blur_three(highlight, near_a, near_b, filmviz_halation_box_radius(settings.halation_radius));
        blur_three(highlight, far_a, far_b, filmviz_halation_box_radius(settings.halation_radius * 2.2f));
        cl_kernel combine = make_kernel("filmviz_combine_halation");
        spatial.horizontal = 0;
        cl_mem combine_params = make_constant(&spatial, sizeof(spatial));

        if (status == CL_SUCCESS)
            status = clSetKernelArg(combine, 0, sizeof(prepared), &prepared);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(combine, 1, sizeof(highlight), &highlight);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(combine, 2, sizeof(near_a), &near_a);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(combine, 3, sizeof(far_a), &far_a);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(combine, 4, sizeof(combine_params), &combine_params);

        enqueue(combine, source_width, source_height);
        params.reserved_header[0] = 1u;
    }

    cl_mem dense_a = nullptr, dense_b = nullptr, direct_destination = destination_buffer;

    const std::size_t residual_bytes = use_grain ? render_width * render_height * sizeof(float) * 4u
                                                 : sizeof(float) * 4u;

    cl_mem negative_residual = make_temporary(residual_bytes), print_residual = make_temporary(residual_bytes);

    FilmvizDirectParams direct_params = params;

    if (use_mtf || use_grain) {
        const std::size_t bytes = render_width * render_height * sizeof(float) * 4u;

        dense_a = make_temporary(bytes);
        dense_b = make_temporary(bytes);
        direct_destination = dense_a;
        direct_params.destination_x1 = render_x1;
        direct_params.destination_y1 = render_y1;
        direct_params.destination_x2 = render_x2;
        direct_params.destination_y2 = render_y2;
        direct_params.destination_row_bytes = static_cast<std::uint32_t>(render_width * sizeof(float) * 4u);
    }

    cl_mem direct_params_buffer = make_constant(&direct_params, sizeof(direct_params));
    cl_kernel direct = make_kernel("filmviz_direct");

    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 0, sizeof(source_buffer), &source_buffer);
    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 1, sizeof(direct_destination), &direct_destination);
    for (std::size_t i = 0; status == CL_SUCCESS && i < impl_->resources->buffers.size(); ++i)
        status = clSetKernelArg(direct, static_cast<cl_uint>(i + 2), sizeof(cl_mem), &impl_->resources->buffers[i]);

    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 14, sizeof(direct_params_buffer), &direct_params_buffer);
    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 15, sizeof(prepared), &prepared);
    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 16, sizeof(negative_residual), &negative_residual);
    if (status == CL_SUCCESS)
        status = clSetKernelArg(direct, 17, sizeof(print_residual), &print_residual);
    if (split)
        set_args(direct, { { 18, &split_calibration }, { 19, &split_buffer }, { 20, &split_print } });

    enqueue(direct, render_width, render_height);

    const auto filter = [&](cl_mem input, float negative_amount, float print_amount, bool gamma24,
                            bool signed_residual) {
        if (status != CL_SUCCESS)
            return;

        SpatialResponseModel::Settings settings_mtf;

        settings_mtf.image_width_mm = settings.image_width_mm;
        settings_mtf.negative_amount = negative_amount;
        settings_mtf.print_amount = print_amount;
        settings_mtf.sampling_width_pixels = static_cast<int>(source_width);

        std::array<std::vector<float>, 3> channel_weights;

        if (!impl_->resources->spatial_response.kernels(static_cast<int>(render_width), settings_mtf, channel_weights)) {
            status = CL_INVALID_VALUE;
            return;
        }

        std::vector<float> weights;

        for (const auto& channel : channel_weights)
            weights.insert(weights.end(), channel.begin(), channel.end());

        cl_mem weight_buffer = make_constant(weights.data(), weights.size() * sizeof(float));
        spatial.width = static_cast<std::uint32_t>(render_width);
        spatial.height = static_cast<std::uint32_t>(render_height);
        spatial.radius = static_cast<std::uint32_t>(channel_weights[0].size() / 2u);
        spatial.gamma24 = gamma24 ? 1u : 0u;
        spatial.reserved[0] = signed_residual ? 1u : 0u;
        cl_kernel mtf = make_kernel("filmviz_mtf");

        auto run_mtf = [&](cl_mem src, cl_mem dst, std::uint32_t horizontal) {
            spatial.horizontal = horizontal;
            cl_mem sb = make_constant(&spatial, sizeof(spatial));

            if (status == CL_SUCCESS)
                status = clSetKernelArg(mtf, 0, sizeof(src), &src);
            if (status == CL_SUCCESS)
                status = clSetKernelArg(mtf, 1, sizeof(dst), &dst);
            if (status == CL_SUCCESS)
                status = clSetKernelArg(mtf, 2, sizeof(weight_buffer), &weight_buffer);
            if (status == CL_SUCCESS)
                status = clSetKernelArg(mtf, 3, sizeof(sb), &sb);

            enqueue(mtf, render_width, render_height);
        };

        run_mtf(input, dense_b, 1);
        run_mtf(dense_b, input, 0);
    };

    if (use_mtf)
        filter(dense_a, settings.negative_mtf_amount, print_mtf_amount, settings.output_profile == 1, use_grain);
    if (use_grain && print_mtf_amount > 0.0f)
        filter(negative_residual, 0.0f, print_mtf_amount, false, true);
    if (use_mtf || use_grain) {
        cl_mem output_params = make_constant(&params, sizeof(params));
        cl_kernel copy = make_kernel("filmviz_copy_dense");

        if (status == CL_SUCCESS)
            status = clSetKernelArg(copy, 0, sizeof(dense_a), &dense_a);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(copy, 1, sizeof(destination_buffer), &destination_buffer);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(copy, 2, sizeof(output_params), &output_params);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(copy, 3, sizeof(negative_residual), &negative_residual);
        if (status == CL_SUCCESS)
            status = clSetKernelArg(copy, 4, sizeof(print_residual), &print_residual);

        enqueue(copy, render_width, render_height);
    }

    for (cl_mem value : temporary_buffers)
        if (value)
            clReleaseMemObject(value);
    if (status != CL_SUCCESS) {
        error = opencl_error("OpenCL spatial render", status);
        return false;
    }

    if (settings.output_profile > 1) {
        const std::size_t row_bytes = render_width * 4u * sizeof(float);
        std::vector<float> pixels(render_width * render_height * 4u);

        for (std::size_t y = 0; y < render_height; ++y) {
            const std::size_t offset = (render_y1 - destination.y1 + y) * destination.row_bytes
                                       + (render_x1 - destination.x1) * 4u * sizeof(float);

            status = clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, offset, row_bytes,
                                         pixels.data() + y * render_width * 4u, 0, nullptr, nullptr);

            if (status != CL_SUCCESS) {
                error = opencl_error("OCIO output download", status);
                return false;
            }
        }

        try {
            apply_row_bands(pixels.data(), render_width, render_height, row_bytes,
                            [&](float* rows, std::size_t width, std::size_t height) {
                                impl_->output_transform->apply(rows, static_cast<int>(width), static_cast<int>(height),
                                                               4, row_bytes);
                            });
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        }

        for (std::size_t y = 0; y < render_height; ++y) {
            const std::size_t offset = (render_y1 - destination.y1 + y) * destination.row_bytes
                                       + (render_x1 - destination.x1) * 4u * sizeof(float);

            status = clEnqueueWriteBuffer(queue, destination_buffer, CL_TRUE, offset, row_bytes,
                                          pixels.data() + y * render_width * 4u, 0, nullptr, nullptr);

            if (status != CL_SUCCESS) {
                error = opencl_error("OCIO output upload", status);
                return false;
            }
        }
    }

    return true;
}

bool
FilmvizDirectOpenCLProcessor::render_cpu_bridge(FilmvizOfxProcessor& cpu_processor, void* command_queue,
                                                const FilmvizOfxOpenCLFrame& source,
                                                const FilmvizOfxOpenCLFrame& destination, int render_x1, int render_y1,
                                                int render_x2, int render_y2, double time,
                                                const FilmvizOfxProcessor::Abort& abort, std::string& error)
{
    cl_command_queue queue = reinterpret_cast<cl_command_queue>(command_queue);
    cl_mem source_buffer = reinterpret_cast<cl_mem>(source.buffer);
    cl_mem destination_buffer = reinterpret_cast<cl_mem>(destination.buffer);

    std::size_t source_size = 0, destination_size = 0;

    cl_int status = clGetMemObjectInfo(source_buffer, CL_MEM_SIZE, sizeof(source_size), &source_size, nullptr);

    if (status == CL_SUCCESS)
        status = clGetMemObjectInfo(destination_buffer, CL_MEM_SIZE, sizeof(destination_size), &destination_size,
                                    nullptr);

    std::vector<unsigned char> source_bytes(source_size), destination_bytes(destination_size);

    if (status == CL_SUCCESS)
        status = clEnqueueReadBuffer(queue, source_buffer, CL_TRUE, 0, source_size, source_bytes.data(), 0, nullptr,
                                     nullptr);
    if (status == CL_SUCCESS)
        status = clEnqueueReadBuffer(queue, destination_buffer, CL_TRUE, 0, destination_size, destination_bytes.data(),
                                     0, nullptr, nullptr);
    if (status != CL_SUCCESS) {
        error = opencl_error("OpenCL CPU bridge download", status);
        return false;
    }

    FilmvizOfxFrame cpu_source;

    cpu_source.x1 = source.x1;
    cpu_source.y1 = source.y1;
    cpu_source.x2 = source.x2;
    cpu_source.y2 = source.y2;
    cpu_source.row_bytes = source.row_bytes;
    cpu_source.data = reinterpret_cast<float*>(source_bytes.data());

    FilmvizOfxFrame cpu_destination;

    cpu_destination.x1 = destination.x1;
    cpu_destination.y1 = destination.y1;
    cpu_destination.x2 = destination.x2;
    cpu_destination.y2 = destination.y2;
    cpu_destination.row_bytes = destination.row_bytes;
    cpu_destination.data = reinterpret_cast<float*>(destination_bytes.data());

    if (!cpu_processor.render(cpu_source, cpu_destination, render_x1, render_y1, render_x2, render_y2, time, abort,
                              error))
        return false;

    status = clEnqueueWriteBuffer(queue, destination_buffer, CL_TRUE, 0, destination_size, destination_bytes.data(), 0,
                                  nullptr, nullptr);

    if (status != CL_SUCCESS) {
        error = opencl_error("OpenCL CPU bridge upload", status);
        return false;
    }

    return true;
}
