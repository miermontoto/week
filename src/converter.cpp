#include "converter.h"
#include <iostream>
#include <format>

namespace week {

Converter::Converter(const std::string& input_path, const std::string& output_path,
                     OutputFormat format, int gif_fps)
    : input_path_(input_path), output_path_(output_path), format_(format), gif_fps_(gif_fps) {}

std::vector<std::string> Converter::build_args() const {
    std::vector<std::string> args = {"ffmpeg", "-y", "-i", input_path_};

    switch (format_) {
        case OutputFormat::MP4:
            args.insert(args.end(), {
                "-c:v", "libx264", "-preset", "slow", "-crf", "20",
                "-pix_fmt", "yuv420p", "-movflags", "+faststart"
            });
            break;

        case OutputFormat::WEBM:
            args.insert(args.end(), {
                "-c:v", "libvpx-vp9", "-crf", "30", "-b:v", "0",
                "-pix_fmt", "yuv420p", "-deadline", "good"
            });
            break;

        case OutputFormat::GIF: {
            // filtro de un solo paso con split, palettegen y paletteuse
            auto vf = std::format(
                "fps={},scale=iw:-1:flags=lanczos,split[s0][s1];"
                "[s0]palettegen=stats_mode=diff[p];"
                "[s1][p]paletteuse=dither=floyd_steinberg",
                gif_fps_
            );
            args.insert(args.end(), {"-vf", vf});
            break;
        }
    }

    args.push_back(output_path_);
    return args;
}

void Converter::run(DoneCallback callback) {
    callback_ = std::move(callback);

    auto args = build_args();

    // convertir a vector de char* para Gio::Subprocess
    std::vector<std::string> argv;
    for (const auto& a : args) {
        argv.push_back(a);
    }

    try {
        process_ = Gio::Subprocess::create(
            argv,
            Gio::Subprocess::Flags::STDOUT_SILENCE | Gio::Subprocess::Flags::STDERR_PIPE
        );

        process_->wait_async([this](Glib::RefPtr<Gio::AsyncResult>& result) {
            try {
                process_->wait_finish(result);
                if (process_->get_successful()) {
                    if (callback_) callback_(true, "");
                } else {
                    if (callback_) callback_(false, "ffmpeg termino con error");
                }
            } catch (const Glib::Error& e) {
                if (callback_) callback_(false, std::format("error en conversion: {}", e.what()));
            }
        });
    } catch (const Glib::Error& e) {
        if (callback_) callback_(false, std::format("no se pudo iniciar ffmpeg: {}", e.what()));
    }
}

void Converter::cancel() {
    if (process_) {
        process_->force_exit();
    }
}

} // namespace week
