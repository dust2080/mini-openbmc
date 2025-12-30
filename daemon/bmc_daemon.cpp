/*
 * bmc_daemon.cpp - BMC Sensor Monitoring Daemon with Redfish API
 * 
 * Features:
 *   - Async sensor monitoring via poll()
 *   - Periodic sensor polling
 *   - Redfish REST API (GET /redfish/v1/Chassis/1/Thermal)
 */

#include <boost/asio.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/version.hpp>
#include <iostream>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <csignal>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <memory>

#include "../driver/bmc_ioctl.h"

namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = asio::ip::tcp;

static std::atomic<bool> g_running{true};

/* ============================================
 * Helper Functions
 * ============================================ */

std::string format_value(uint8_t type, int32_t value) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    switch (type) {
        case BMC_SENSOR_TYPE_TEMP:    oss << (value / 1000.0); break;
        case BMC_SENSOR_TYPE_FAN:     oss << value; break;
        case BMC_SENSOR_TYPE_VOLTAGE: oss << (value / 1000.0); break;
        default:                      oss << value;
    }
    return oss.str();
}

const char* status_to_string(uint8_t status) {
    switch (status) {
        case BMC_STATUS_OK:            return "OK";
        case BMC_STATUS_WARNING_LOW:   return "Warning";
        case BMC_STATUS_WARNING_HIGH:  return "Warning";
        case BMC_STATUS_CRITICAL_LOW:  return "Critical";
        case BMC_STATUS_CRITICAL_HIGH: return "Critical";
        default:                       return "OK";
    }
}

/* ============================================
 * Redfish JSON Builder
 * ============================================ */

class RedfishBuilder {
public:
    static std::string BuildThermal(int fd) {
        bmc_all_sensors all;
        if (ioctl(fd, BMC_IOCTL_READ_ALL, &all) < 0) {
            return R"({"error": "Failed to read sensors"})";
        }
        
        std::ostringstream json;
        json << std::fixed << std::setprecision(2);
        json << "{\n";
        json << R"(  "@odata.type": "#Thermal.v1_7_0.Thermal",)" << "\n";
        json << R"(  "@odata.id": "/redfish/v1/Chassis/1/Thermal",)" << "\n";
        json << R"(  "Id": "Thermal",)" << "\n";
        json << R"(  "Name": "Thermal Subsystem",)" << "\n";
        
        // Temperatures
        json << R"(  "Temperatures": [)" << "\n";
        bool first_temp = true;
        for (int i = 0; i < all.count; i++) {
            if (all.sensors[i].sensor_type == BMC_SENSOR_TYPE_TEMP) {
                if (!first_temp) json << ",\n";
                first_temp = false;
                json << "    {\n";
                json << R"(      "@odata.id": "/redfish/v1/Chassis/1/Thermal#/Temperatures/)" << i << R"(",)" << "\n";
                json << R"(      "MemberId": ")" << i << R"(",)" << "\n";
                json << R"(      "Name": ")" << all.sensors[i].name << R"(",)" << "\n";
                json << R"(      "ReadingCelsius": )" << (all.sensors[i].value / 1000.0) << ",\n";
                json << R"(      "Status": {"State": "Enabled", "Health": ")" << status_to_string(all.sensors[i].status) << R"("})";
                json << "\n    }";
            }
        }
        json << "\n  ],\n";
        
        // Fans
        json << R"(  "Fans": [)" << "\n";
        bool first_fan = true;
        for (int i = 0; i < all.count; i++) {
            if (all.sensors[i].sensor_type == BMC_SENSOR_TYPE_FAN) {
                if (!first_fan) json << ",\n";
                first_fan = false;
                json << "    {\n";
                json << R"(      "@odata.id": "/redfish/v1/Chassis/1/Thermal#/Fans/)" << i << R"(",)" << "\n";
                json << R"(      "MemberId": ")" << i << R"(",)" << "\n";
                json << R"(      "Name": ")" << all.sensors[i].name << R"(",)" << "\n";
                json << R"(      "Reading": )" << all.sensors[i].value << ",\n";
                json << R"(      "ReadingUnits": "RPM",)" << "\n";
                json << R"(      "Status": {"State": "Enabled", "Health": ")" << status_to_string(all.sensors[i].status) << R"("})";
                json << "\n    }";
            }
        }
        json << "\n  ],\n";
        
        // Voltages (as additional property)
        json << R"(  "Voltages": [)" << "\n";
        bool first_volt = true;
        for (int i = 0; i < all.count; i++) {
            if (all.sensors[i].sensor_type == BMC_SENSOR_TYPE_VOLTAGE) {
                if (!first_volt) json << ",\n";
                first_volt = false;
                json << "    {\n";
                json << R"(      "@odata.id": "/redfish/v1/Chassis/1/Thermal#/Voltages/)" << i << R"(",)" << "\n";
                json << R"(      "MemberId": ")" << i << R"(",)" << "\n";
                json << R"(      "Name": ")" << all.sensors[i].name << R"(",)" << "\n";
                json << R"(      "ReadingVolts": )" << (all.sensors[i].value / 1000.0) << ",\n";
                json << R"(      "Status": {"State": "Enabled", "Health": ")" << status_to_string(all.sensors[i].status) << R"("})";
                json << "\n    }";
            }
        }
        json << "\n  ]\n";
        
        json << "}";
        return json.str();
    }
    
    static std::string BuildServiceRoot() {
        return R"({
  "@odata.type": "#ServiceRoot.v1_0_0.ServiceRoot",
  "@odata.id": "/redfish/v1",
  "Id": "RootService",
  "Name": "Mini OpenBMC Service",
  "RedfishVersion": "1.0.0",
  "Chassis": {"@odata.id": "/redfish/v1/Chassis"}
})";
    }
    
    static std::string BuildChassis() {
        return R"({
  "@odata.type": "#ChassisCollection.ChassisCollection",
  "@odata.id": "/redfish/v1/Chassis",
  "Name": "Chassis Collection",
  "Members": [{"@odata.id": "/redfish/v1/Chassis/1"}],
  "Members@odata.count": 1
})";
    }
    
    static std::string BuildChassisOne() {
        return R"({
  "@odata.type": "#Chassis.v1_0_0.Chassis",
  "@odata.id": "/redfish/v1/Chassis/1",
  "Id": "1",
  "Name": "Main Chassis",
  "ChassisType": "RackMount",
  "Thermal": {"@odata.id": "/redfish/v1/Chassis/1/Thermal"}
})";
    }
};

/* ============================================
 * HTTP Session
 * ============================================ */

class HttpSession : public std::enable_shared_from_this<HttpSession> {
public:
    HttpSession(tcp::socket socket, int bmc_fd)
        : socket_(std::move(socket))
        , bmc_fd_(bmc_fd)
    {}
    
    void Start() {
        ReadRequest();
    }

private:
    void ReadRequest() {
        auto self = shared_from_this();
        http::async_read(socket_, buffer_, request_,
            [self](beast::error_code ec, std::size_t) {
                if (!ec) {
                    self->HandleRequest();
                }
            });
    }
    
    void HandleRequest() {
        response_.version(request_.version());
        response_.keep_alive(false);
        response_.set(http::field::server, "Mini-OpenBMC/1.0");
        response_.set(http::field::content_type, "application/json");
        
        std::string target(request_.target());
        std::string body;
        
        if (target == "/redfish/v1" || target == "/redfish/v1/") {
            body = RedfishBuilder::BuildServiceRoot();
            response_.result(http::status::ok);
        }
        else if (target == "/redfish/v1/Chassis" || target == "/redfish/v1/Chassis/") {
            body = RedfishBuilder::BuildChassis();
            response_.result(http::status::ok);
        }
        else if (target == "/redfish/v1/Chassis/1" || target == "/redfish/v1/Chassis/1/") {
            body = RedfishBuilder::BuildChassisOne();
            response_.result(http::status::ok);
        }
        else if (target == "/redfish/v1/Chassis/1/Thermal" || target == "/redfish/v1/Chassis/1/Thermal/") {
            body = RedfishBuilder::BuildThermal(bmc_fd_);
            response_.result(http::status::ok);
        }
        else {
            body = R"({"error": "Not Found"})";
            response_.result(http::status::not_found);
        }
        
        response_.body() = body;
        response_.prepare_payload();
        
        WriteResponse();
    }
    
    void WriteResponse() {
        auto self = shared_from_this();
        http::async_write(socket_, response_,
            [self](beast::error_code ec, std::size_t) {
                self->socket_.shutdown(tcp::socket::shutdown_send, ec);
            });
    }
    
    tcp::socket socket_;
    beast::flat_buffer buffer_;
    http::request<http::string_body> request_;
    http::response<http::string_body> response_;
    int bmc_fd_;
};

/* ============================================
 * HTTP Server
 * ============================================ */

class HttpServer : public std::enable_shared_from_this<HttpServer> {
public:
    HttpServer(asio::io_context& ioc, uint16_t port, int bmc_fd)
        : acceptor_(ioc, tcp::endpoint(tcp::v4(), port))
        , bmc_fd_(bmc_fd)
    {}
    
    void Start() {
        Accept();
        std::cout << "[Redfish] Listening on http://localhost:" 
                  << acceptor_.local_endpoint().port() << "/redfish/v1\n";
    }

private:
    void Accept() {
        acceptor_.async_accept(
            [self = shared_from_this()](beast::error_code ec, tcp::socket socket) {
                if (!ec) {
                    std::make_shared<HttpSession>(std::move(socket), self->bmc_fd_)->Start();
                }
                if (g_running) {
                    self->Accept();
                }
            });
    }
    
    tcp::acceptor acceptor_;
    int bmc_fd_;
};

/* ============================================
 * BMC Monitor (same as before)
 * ============================================ */

class BmcMonitor : public std::enable_shared_from_this<BmcMonitor> {
public:
    BmcMonitor(asio::io_context& ioc, const std::string& device_path)
        : ioc_(ioc)
        , stream_(ioc)
        , timer_(ioc)
        , device_path_(device_path)
    {}
    
    bool Start() {
        fd_ = open(device_path_.c_str(), O_RDWR | O_NONBLOCK);
        if (fd_ < 0) {
            std::cerr << "Failed to open " << device_path_ << ": " 
                      << strerror(errno) << std::endl;
            return false;
        }
        
        stream_.assign(fd_);
        
        if (ioctl(fd_, BMC_IOCTL_ENABLE_ALERT, nullptr) < 0) {
            std::cerr << "Failed to enable alerts" << std::endl;
            return false;
        }
        
        std::cout << "[Monitor] Started monitoring " << device_path_ << std::endl;
        
        StartAsyncRead();
        StartPeriodicPoll();
        
        return true;
    }
    
    void Stop() {
        if (fd_ >= 0) {
            ioctl(fd_, BMC_IOCTL_DISABLE_ALERT, nullptr);
            stream_.release();
            close(fd_);
            fd_ = -1;
        }
        timer_.cancel();
    }
    
    int GetFd() const { return fd_; }

private:
    void StartAsyncRead() {
        stream_.async_wait(
            asio::posix::stream_descriptor::wait_read,
            [self = shared_from_this()](const boost::system::error_code& ec) {
                self->OnReadReady(ec);
            });
    }
    
    void OnReadReady(const boost::system::error_code& ec) {
        if (ec) return;
        
        bmc_alert_event alert;
        if (read(fd_, &alert, sizeof(alert)) == sizeof(alert)) {
            auto now = std::chrono::system_clock::now();
            auto time = std::chrono::system_clock::to_time_t(now);
            std::cout << "\n[" << std::put_time(std::localtime(&time), "%H:%M:%S") 
                      << "] 🚨 ALERT Sensor:" << (int)alert.sensor_id
                      << " " << status_to_string(alert.old_status)
                      << "->" << status_to_string(alert.new_status) << "\n";
            alert_count_++;
        }
        
        if (g_running) StartAsyncRead();
    }
    
    void StartPeriodicPoll() {
        timer_.expires_after(std::chrono::seconds(5));
        timer_.async_wait([self = shared_from_this()](const boost::system::error_code& ec) {
            if (!ec && g_running) {
                self->PrintSensorSummary();
                self->StartPeriodicPoll();
            }
        });
    }
    
    void PrintSensorSummary() {
        bmc_all_sensors all;
        if (ioctl(fd_, BMC_IOCTL_READ_ALL, &all) < 0) return;
        
        auto now = std::chrono::system_clock::now();
        auto time = std::chrono::system_clock::to_time_t(now);
        
        std::cout << "[" << std::put_time(std::localtime(&time), "%H:%M:%S") << "] ";
        for (int i = 0; i < all.count && i < 5; i++) {
            std::cout << all.sensors[i].name << ":" << format_value(all.sensors[i].sensor_type, all.sensors[i].value) << " ";
        }
        std::cout << "(alerts:" << alert_count_ << ")\n";
    }
    
    asio::io_context& ioc_;
    asio::posix::stream_descriptor stream_;
    asio::steady_timer timer_;
    std::string device_path_;
    int fd_ = -1;
    uint32_t alert_count_ = 0;
};

/* ============================================
 * Main
 * ============================================ */

void signal_handler(int) { g_running = false; }

int main(int argc, char* argv[]) {
    uint16_t port = 8080;
    if (argc > 1) port = std::atoi(argv[1]);
    
    std::cout << "========================================\n";
    std::cout << "Mini OpenBMC Daemon + Redfish API\n";
    std::cout << "========================================\n\n";
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    asio::io_context ioc;
    
    auto monitor = std::make_shared<BmcMonitor>(ioc, "/dev/bmc_sensor");
    if (!monitor->Start()) return 1;
    
    auto server = std::make_shared<HttpServer>(ioc, port, monitor->GetFd());
    server->Start();
    
    std::cout << "\nPress Ctrl+C to stop\n\n";
    
    while (g_running) {
        ioc.run_for(std::chrono::milliseconds(100));
        ioc.restart();
    }
    
    monitor->Stop();
    std::cout << "\n[Daemon] Shutdown complete\n";
    
    return 0;
}
