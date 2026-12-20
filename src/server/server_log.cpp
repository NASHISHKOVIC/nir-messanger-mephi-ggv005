#include <string>

#include "nir/relay.hpp"

namespace nir::server {

bool FrameLog::open(const std::string& path) {
    return log_.open(path, "ts_us,conn,name,dir,type,msg_id,seq,payload_len,frame_len,record_len");
}

void FrameLog::record(int conn, std::string_view name, std::string_view direction, const FrameInfo& info) {
    log_.row({
        std::to_string(now_us()),
        std::to_string(conn),
        csv_field(name),
        std::string(direction),
        std::string(type_name(info.type)),
        std::to_string(info.msg_id),
        std::to_string(info.seq),
        std::to_string(info.payload_len),
        std::to_string(info.frame_len),
        std::to_string(info.frame_len + kTlsOverhead),
    });
}

}
