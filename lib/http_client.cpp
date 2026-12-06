#include "http_client.hpp"

#include <array>
#include <cerrno>
#include <csignal>
#include <stdexcept>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace arbitrage {
namespace {

struct CurlProcess {
    pid_t pid;
    int output;

    ~CurlProcess()
    {
        close(output);
        if (pid > 0) {
            kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
        }
    }
};

}

std::string http_get(const std::string& url)
{
    if (url.rfind("https://", 0) != 0 || url.find_first_of("\r\n") != std::string::npos ||
        url.find('\0') != std::string::npos) {
        throw std::invalid_argument("Only HTTPS URLs are supported");
    }
    int descriptors[2];
    if (pipe(descriptors) != 0) {
        throw std::runtime_error("Cannot create HTTP process pipe");
    }
    const auto pid = fork();
    if (pid < 0) {
        close(descriptors[0]);
        close(descriptors[1]);
        throw std::runtime_error("Cannot start HTTP process");
    }
    if (pid == 0) {
        close(descriptors[0]);
        if (dup2(descriptors[1], STDOUT_FILENO) < 0 || dup2(descriptors[1], STDERR_FILENO) < 0) {
            _exit(126);
        }
        if (descriptors[1] != STDOUT_FILENO && descriptors[1] != STDERR_FILENO) {
            close(descriptors[1]);
        }
        execlp("curl", "curl", "--disable", "--silent", "--show-error", "--fail",
               "--proto", "=https", "--connect-timeout", "5", "--max-time", "10",
               "--max-filesize", "1048576", "--user-agent", "Vega-Arbitrage/1.0",
               "--header", "Accept: application/json", "--header", "Cache-Control: no-cache",
               "--write-out", "\n%{http_code}", "--url", url.c_str(),
               static_cast<char*>(nullptr));
        _exit(127);
    }
    close(descriptors[1]);
    CurlProcess process{pid, descriptors[0]};
    std::string response;
    std::array<char, 8192> buffer{};
    while (true) {
        const auto count = read(process.output, buffer.data(), buffer.size());
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw std::runtime_error("Cannot read HTTP response");
        }
        if (count == 0) {
            break;
        }
        if (response.size() + static_cast<std::size_t>(count) > maximum_response_bytes + 4) {
            throw std::runtime_error("HTTP response exceeds 1 MiB");
        }
        response.append(buffer.data(), static_cast<std::size_t>(count));
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(process.pid, &status, 0);
    } while (waited < 0 && errno == EINTR);
    process.pid = -1;
    if (waited < 0 || !WIFEXITED(status)) {
        throw std::runtime_error("HTTP process did not complete normally");
    }
    if (WEXITSTATUS(status) == 127) {
        throw std::runtime_error("Cannot execute curl; install curl with HTTPS support");
    }
    if (WEXITSTATUS(status) != 0) {
        throw std::runtime_error("HTTPS request failed for " + url + ": " + response.substr(0, 300));
    }
    const auto separator = response.rfind('\n');
    if (separator == std::string::npos || response.substr(separator + 1) != "200") {
        throw std::runtime_error("Expected HTTP 200 from " + url);
    }
    response.resize(separator);
    return response;
}

}
