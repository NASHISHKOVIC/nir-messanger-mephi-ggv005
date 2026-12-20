#include <string>

#include "messages.hpp"

namespace nir::client {

bool LabelLog::open(const std::string& path) {
    return log_.open(path, "ts_us,msg_id,class,frames,bytes");
}

void LabelLog::record(std::uint32_t msg_id, std::string_view label, std::size_t frames, std::size_t bytes) {
    log_.row({
        std::to_string(now_us()),
        std::to_string(msg_id),
        std::string(label),
        std::to_string(frames),
        std::to_string(bytes),
    });
}

}
