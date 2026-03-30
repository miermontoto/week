#pragma once

#include "config.h"
#include <giomm.h>
#include <functional>
#include <string>

namespace week {

class Converter {
public:
    using DoneCallback = std::function<void(bool success, std::string error)>;

    Converter(const std::string& input_path, const std::string& output_path,
              OutputFormat format, int gif_fps = DEFAULT_GIF_FPS);

    void run(DoneCallback callback);
    void cancel();

private:
    std::vector<std::string> build_args() const;

    std::string input_path_;
    std::string output_path_;
    OutputFormat format_;
    int gif_fps_;
    Glib::RefPtr<Gio::Subprocess> process_;
    DoneCallback callback_;
};

} // namespace week
