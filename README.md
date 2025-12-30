# Mini OpenBMC Sensor Driver

A learning project that implements a simplified OpenBMC-style sensor monitoring system as a Linux kernel driver.

## 🎯 Project Goals

This project demonstrates:
- **ioctl control** for sensor reading and configuration
- **poll()** mechanism for async alert notification  
- **Timer-based** periodic sensor polling
- **Threshold monitoring** with status tracking

## 📁 Project Structure

```
mini-openbmc/
├── driver/
│   ├── bmc_ioctl.h          # Shared header (kernel + userspace)
│   ├── bmc_sensor_driver.c  # Kernel module
│   ├── bmc_test_app.c       # Test application
│   └── Makefile
├── daemon/                   # Phase 3: Userspace daemon (TODO)
└── docs/                     # Documentation
```

## 🔧 Building

```bash
cd driver

# Build everything
make

# Or build separately
make module    # Kernel module only
make app       # Test app only
```

## 🚀 Usage

```bash
# Load the driver
make install

# Run all tests
make test

# Monitor sensors continuously
make monitor

# Stress test (triggers many alerts)
make stress

# View kernel logs
make log

# Unload driver
make uninstall

# Complete test cycle
make fulltest
```

## 📊 Sensors

The driver simulates 5 BMC sensors:

| ID | Name        | Type        | Base Value | Unit    |
|----|-------------|-------------|------------|---------|
| 0  | CPU_Temp    | Temperature | 45.0       | °C      |
| 1  | System_Fan  | Fan         | 3000       | RPM     |
| 2  | P12V        | Voltage     | 12.000     | V       |
| 3  | P5V         | Voltage     | 5.000      | V       |
| 4  | P3V3        | Voltage     | 3.300      | V       |

## 🔌 ioctl Commands

```c
// Read sensors
BMC_IOCTL_READ_SENSOR    // Read single sensor
BMC_IOCTL_READ_ALL       // Read all sensors

// Threshold configuration
BMC_IOCTL_SET_THRESHOLD  // Set sensor thresholds
BMC_IOCTL_GET_THRESHOLD  // Get sensor thresholds

// Alert control
BMC_IOCTL_ENABLE_ALERT   // Enable alert monitoring
BMC_IOCTL_DISABLE_ALERT  // Disable alert monitoring

// Driver control
BMC_IOCTL_SET_POLL_INTERVAL  // Set polling interval (ms)
BMC_IOCTL_GET_STATUS         // Get driver status
BMC_IOCTL_RESET              // Reset to defaults
```

## 🚨 Alert System

1. **Configure thresholds** for each sensor
2. **Enable alerts** with `BMC_IOCTL_ENABLE_ALERT`
3. **Wait with poll()** for threshold crossing
4. **Read alert** with `read()` system call

```c
// Enable alerts
ioctl(fd, BMC_IOCTL_ENABLE_ALERT, NULL);

// Wait for alert
struct pollfd pfd = {.fd = fd, .events = POLLIN};
poll(&pfd, 1, -1);

// Read alert event
struct bmc_alert_event alert;
read(fd, &alert, sizeof(alert));
```

## 🔗 Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                      User Space                              │
│  ┌─────────────┐    ┌─────────────┐    ┌─────────────┐      │
│  │  Test App   │    │   Daemon    │    │  Redfish    │      │
│  │             │    │  (TODO)     │    │  (TODO)     │      │
│  └──────┬──────┘    └──────┬──────┘    └──────┬──────┘      │
│         │                  │                  │              │
│         └──────────────────┼──────────────────┘              │
│                            │                                 │
│                     /dev/bmc_sensor                          │
├────────────────────────────┼─────────────────────────────────┤
│                      Kernel Space                            │
│                            │                                 │
│  ┌─────────────────────────┴─────────────────────────────┐  │
│  │              BMC Sensor Driver                         │  │
│  │                                                        │  │
│  │  ┌──────────┐  ┌──────────┐  ┌──────────────────────┐ │  │
│  │  │  ioctl   │  │  poll()  │  │   Timer Callback     │ │  │
│  │  │ handler  │  │  handler │  │   (sensor polling)   │ │  │
│  │  └──────────┘  └──────────┘  └──────────────────────┘ │  │
│  │                                                        │  │
│  │  ┌──────────────────────────────────────────────────┐ │  │
│  │  │              Sensor Array                         │ │  │
│  │  │  [0] CPU_Temp  [1] Fan  [2] P12V  [3] P5V  ...   │ │  │
│  │  └──────────────────────────────────────────────────┘ │  │
│  └────────────────────────────────────────────────────────┘  │
└──────────────────────────────────────────────────────────────┘
```

## 📝 Development Phases

- [x] **Phase 1**: BMC ioctl driver with sensor simulation
- [ ] **Phase 2**: Threshold alert system (poll + wake_up)
- [ ] **Phase 3**: Userspace daemon with Boost.Asio
- [ ] **Phase 4**: Redfish REST API

## 📚 Related Projects

This project integrates techniques from:
- `linux-driver-learning/03-ioctl-control` - ioctl pattern
- `linux-driver-learning/04-poll-select` - poll/wait queue
- `linux-driver-learning/05-interrupt-handling` - timer + wake_up
- `hft-trading-system` - Boost.Asio event loop

## 📄 License

GPL v2

## 👤 Author

Jeff
