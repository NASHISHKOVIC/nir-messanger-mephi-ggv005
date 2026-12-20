#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <random>
#include <spawn.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

std::string read_all(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::string> lines_of(const fs::path& path) {
    std::vector<std::string> lines;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> parts;
    std::stringstream ss(line);
    for (std::string part; std::getline(ss, part, sep);) {
        parts.push_back(part);
    }
    return parts;
}

std::uint16_t free_port() {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    socklen_t len = sizeof(addr);
    ::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len);
    ::close(fd);
    return ntohs(addr.sin_port);
}

class Process {
public:
    Process() = default;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    ~Process() { kill(); }

    bool start(const std::vector<std::string>& args, const fs::path& output, bool with_input) {
        output_ = output;
        int pipe_fds[2] = {-1, -1};
        if (with_input && ::pipe(pipe_fds) != 0) {
            return false;
        }

        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        if (with_input) {
            posix_spawn_file_actions_adddup2(&actions, pipe_fds[0], STDIN_FILENO);
            posix_spawn_file_actions_addclose(&actions, pipe_fds[0]);
            posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
        } else {
            posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        }
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output_.c_str(), O_WRONLY | O_CREAT | O_TRUNC,
                                         0644);
        posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);

        std::vector<char*> argv;
        for (const std::string& arg : args) {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);

        const int rc = posix_spawn(&pid_, argv[0], &actions, nullptr, argv.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
        if (with_input) {
            ::close(pipe_fds[0]);
            input_ = pipe_fds[1];
        }
        return rc == 0;
    }

    void write_line(const std::string& line) {
        const std::string data = line + "\n";
        ASSERT_EQ(::write(input_, data.data(), data.size()), static_cast<ssize_t>(data.size()));
    }

    void close_input() {
        if (input_ >= 0) {
            ::close(input_);
            input_ = -1;
        }
    }

    bool wait_for(const std::string& needle, std::chrono::milliseconds timeout) const {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline) {
            if (output().find(needle) != std::string::npos) {
                return true;
            }
            std::this_thread::sleep_for(20ms);
        }
        return false;
    }

    std::optional<int> wait_exit(std::chrono::milliseconds timeout) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (pid_ > 0 && std::chrono::steady_clock::now() < deadline) {
            int status = 0;
            if (::waitpid(pid_, &status, WNOHANG) == pid_) {
                pid_ = -1;
                return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            }
            std::this_thread::sleep_for(20ms);
        }
        return std::nullopt;
    }

    void signal(int sig) const {
        if (pid_ > 0) {
            ::kill(pid_, sig);
        }
    }

    std::string output() const { return read_all(output_); }

private:
    void kill() {
        close_input();
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            ::waitpid(pid_, nullptr, 0);
            pid_ = -1;
        }
    }

    pid_t pid_ = -1;
    int input_ = -1;
    fs::path output_;
};

struct ModeCase {
    std::string name;
    std::string settings;
};

void PrintTo(const ModeCase& mode, std::ostream* os) {
    *os << mode.name;
}

class EndToEnd : public ::testing::TestWithParam<ModeCase> {
protected:
    void SetUp() override {
        std::string pattern = (fs::temp_directory_path() / "nir-e2e-XXXXXX").string();
        ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
        dir_ = pattern;

        const std::string command = std::string("\"") + NIR_OPENSSL_BIN +
                                    "\" req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes"
                                    " -keyout \"" + (dir_ / "server.key").string() + "\" -out \"" +
                                    (dir_ / "server.crt").string() +
                                    "\" -days 1 -subj /CN=server"
                                    " -addext subjectAltName=DNS:localhost,IP:127.0.0.1 >/dev/null 2>&1";
        ASSERT_EQ(std::system(command.c_str()), 0) << command;

        std::ofstream conf(dir_ / "test.conf");
        conf << "host = 127.0.0.1\n"
             << "port = " << free_port() << "\n"
             << "cert = " << (dir_ / "server.crt").string() << "\n"
             << "key = " << (dir_ / "server.key").string() << "\n"
             << "ca = " << (dir_ / "server.crt").string() << "\n"
             << "log_dir = " << (dir_ / "logs").string() << "\n"
             << "recv_dir = " << (dir_ / "recv").string() << "\n"
             << GetParam().settings;
    }

    void TearDown() override {
        std::error_code ec;
        if (!HasFailure()) {
            fs::remove_all(dir_, ec);
        } else {
            std::cerr << "файлы теста оставлены в " << dir_ << '\n';
        }
    }

    std::string conf() const { return (dir_ / "test.conf").string(); }

    fs::path dir_;
};

TEST_P(EndToEnd, TextAndPhoto) {
    std::vector<char> photo(50'000);
    std::mt19937 rng(1);
    for (char& c : photo) {
        c = static_cast<char>(rng());
    }
    const fs::path photo_path = dir_ / "photo.jpg";
    std::ofstream(photo_path, std::ios::binary).write(photo.data(), static_cast<std::streamsize>(photo.size()));

    Process server;
    ASSERT_TRUE(server.start({NIR_SERVER_BIN, conf()}, dir_ / "server.out", false));
    ASSERT_TRUE(server.wait_for("жду клиентов", 10s)) << server.output();

    Process bob;
    ASSERT_TRUE(bob.start({NIR_CLIENT_BIN, "bob", conf()}, dir_ / "bob.out", true));
    ASSERT_TRUE(server.wait_for("bob в чате", 10s)) << server.output() << bob.output();

    Process alice;
    ASSERT_TRUE(alice.start({NIR_CLIENT_BIN, "alice", conf()}, dir_ / "alice.out", true));
    ASSERT_TRUE(server.wait_for("alice в чате", 10s)) << server.output() << alice.output();

    alice.write_line("привет, Боб");
    alice.write_line("/typing");
    alice.write_line("/photo " + photo_path.string());

    ASSERT_TRUE(bob.wait_for("<< #1: привет, Боб", 10s)) << bob.output();
    ASSERT_TRUE(bob.wait_for("фото 50000 байт, SHA-256 совпадает", 15s)) << bob.output();
    ASSERT_TRUE(alice.wait_for("<< #3 прочитано", 10s)) << alice.output();

    const fs::path saved = dir_ / "recv" / "bob_photo_3.bin";
    ASSERT_TRUE(fs::exists(saved));
    EXPECT_EQ(read_all(saved), std::string(photo.begin(), photo.end()));

    alice.write_line("/quit");
    alice.close_input();
    bob.close_input();
    EXPECT_EQ(alice.wait_exit(10s), 0) << alice.output();
    EXPECT_EQ(bob.wait_exit(10s), 0) << bob.output();

    server.signal(SIGTERM);
    EXPECT_EQ(server.wait_exit(10s), 0) << server.output();

    const auto labels = lines_of(dir_ / "logs" / "labels_alice.csv");
    ASSERT_GE(labels.size(), 4u);
    EXPECT_EQ(labels[0], "ts_us,msg_id,class,frames,bytes");
    EXPECT_NE(labels[1].find(",1,TEXT,1,"), std::string::npos);
    EXPECT_NE(labels[2].find(",2,TYPING,1,0"), std::string::npos);
    EXPECT_NE(labels[3].find(",3,PHOTO,4,50000"), std::string::npos);

    const auto frames = lines_of(dir_ / "logs" / "server.csv");
    ASSERT_GT(frames.size(), 1u);
    std::size_t photo_frames = 0;
    for (std::size_t i = 1; i < frames.size(); ++i) {
        const auto fields = split(frames[i], ',');
        ASSERT_EQ(fields.size(), 10u) << frames[i];
        const std::size_t frame_len = std::stoul(fields[8]);
        EXPECT_EQ(std::stoul(fields[9]), frame_len + 22);
        if (fields[4] == "PHOTO" && fields[3] == "in") {
            ++photo_frames;
        }
        if (GetParam().name == "M1") {
            EXPECT_EQ(frame_len % 512, 0u) << frames[i];
        }
        if (GetParam().name == "M4") {
            EXPECT_EQ(frame_len, 16384u) << frames[i];
        }
    }
    EXPECT_EQ(photo_frames, 4u);

    EXPECT_TRUE(fs::exists(dir_ / "logs" / "metrics_alice.csv"));
    EXPECT_TRUE(fs::exists(dir_ / "logs" / "metrics_bob.csv"));
    EXPECT_TRUE(fs::exists(dir_ / "logs" / "metrics_server.csv"));
}

INSTANTIATE_TEST_SUITE_P(Modes, EndToEnd,
                         ::testing::Values(ModeCase{"M0", "mode = M0\n"},
                                           ModeCase{"M1", "mode = M1\nB = 512\n"},
                                           ModeCase{"M2", "mode = M2\nT = 100\n"},
                                           ModeCase{"M3", "mode = M3\nlambda = 5\n"},
                                           ModeCase{"M4", "mode = M4\nT = 100\nk = 5\n"}),
                         [](const ::testing::TestParamInfo<ModeCase>& mode) { return mode.param.name; });

TEST(EndToEndErrors, ClientRejectsWrongCertificate) {
    std::string pattern = (fs::temp_directory_path() / "nir-e2e-XXXXXX").string();
    ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
    const fs::path dir = pattern;

    for (const char* name : {"server", "other"}) {
        const std::string command = std::string("\"") + NIR_OPENSSL_BIN +
                                    "\" req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes"
                                    " -keyout \"" + (dir / (std::string(name) + ".key")).string() + "\" -out \"" +
                                    (dir / (std::string(name) + ".crt")).string() +
                                    "\" -days 1 -subj /CN=server"
                                    " -addext subjectAltName=IP:127.0.0.1 >/dev/null 2>&1";
        ASSERT_EQ(std::system(command.c_str()), 0);
    }

    std::ofstream conf(dir / "test.conf");
    conf << "port = " << free_port() << "\n"
         << "cert = " << (dir / "server.crt").string() << "\n"
         << "key = " << (dir / "server.key").string() << "\n"
         << "ca = " << (dir / "other.crt").string() << "\n"
         << "log_dir = " << (dir / "logs").string() << "\n";
    conf.close();

    Process server;
    ASSERT_TRUE(server.start({NIR_SERVER_BIN, (dir / "test.conf").string()}, dir / "server.out", false));
    ASSERT_TRUE(server.wait_for("жду клиентов", 10s)) << server.output();

    Process client;
    ASSERT_TRUE(client.start({NIR_CLIENT_BIN, "eve", (dir / "test.conf").string()}, dir / "eve.out", true));
    EXPECT_EQ(client.wait_exit(15s), 1) << client.output();
    EXPECT_NE(client.output().find("рукопожатие TLS не удалось"), std::string::npos) << client.output();

    server.signal(SIGTERM);
    EXPECT_EQ(server.wait_exit(10s), 0) << server.output();

    std::error_code ec;
    fs::remove_all(dir, ec);
}

}
