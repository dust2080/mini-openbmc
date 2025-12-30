/*
 * bmc_ioctl.h - BMC sensor ioctl command definitions
 * 
 * This header file is shared between kernel driver and user space application.
 * It defines the ioctl commands and data structures for BMC sensor control.
 * 
 * Design follows OpenBMC sensor model with threshold-based alerting.
 */

#ifndef BMC_IOCTL_H
#define BMC_IOCTL_H

#ifdef __KERNEL__
#include <linux/ioctl.h>
#include <linux/types.h>
#else
#include <sys/ioctl.h>
#include <stdint.h>
#endif

/* Device magic number - 'B' for BMC */
#define BMC_IOCTL_MAGIC 'B'

/* ============================================
 * Sensor Types (following OpenBMC convention)
 * ============================================ */

#define BMC_SENSOR_TYPE_TEMP      0x01  /* Temperature sensor */
#define BMC_SENSOR_TYPE_FAN       0x02  /* Fan speed sensor */
#define BMC_SENSOR_TYPE_VOLTAGE   0x03  /* Voltage sensor */
#define BMC_SENSOR_TYPE_CURRENT   0x04  /* Current sensor */
#define BMC_SENSOR_TYPE_POWER     0x05  /* Power sensor */

/* Maximum number of sensors */
#define BMC_MAX_SENSORS           16

/* Sensor name length */
#define BMC_SENSOR_NAME_LEN       32

/* ============================================
 * Sensor Status Flags
 * ============================================ */

#define BMC_STATUS_OK             0x00
#define BMC_STATUS_WARNING_LOW    0x01
#define BMC_STATUS_WARNING_HIGH   0x02
#define BMC_STATUS_CRITICAL_LOW   0x04
#define BMC_STATUS_CRITICAL_HIGH  0x08
#define BMC_STATUS_UNAVAILABLE    0x10

/* ============================================
 * Data Structures
 * ============================================ */

/*
 * Single sensor reading
 * Values are in milli-units for precision without floating point:
 *   - Temperature: milli-Celsius (45500 = 45.5°C)
 *   - Fan: RPM (direct value)
 *   - Voltage: milli-Volts (12050 = 12.050V)
 *   - Current: milli-Amps
 *   - Power: milli-Watts
 */
struct bmc_sensor_reading {
    uint8_t  sensor_id;                     /* Sensor ID (0-15) */
    uint8_t  sensor_type;                   /* BMC_SENSOR_TYPE_* */
    uint8_t  status;                        /* BMC_STATUS_* flags */
    uint8_t  reserved;                      /* Padding for alignment */
    int32_t  value;                         /* Current value in milli-units */
    uint32_t timestamp;                     /* Reading timestamp (jiffies) */
    char     name[BMC_SENSOR_NAME_LEN];     /* Sensor name */
};

/*
 * Threshold configuration for a sensor
 * Set to INT32_MAX or INT32_MIN to disable a threshold
 */
struct bmc_threshold_config {
    uint8_t  sensor_id;                     /* Sensor ID to configure */
    uint8_t  reserved[3];                   /* Padding */
    int32_t  warning_low;                   /* Warning low threshold */
    int32_t  warning_high;                  /* Warning high threshold */
    int32_t  critical_low;                  /* Critical low threshold */
    int32_t  critical_high;                 /* Critical high threshold */
};

/*
 * Alert event structure
 * Returned when poll() indicates data ready
 */
struct bmc_alert_event {
    uint8_t  sensor_id;                     /* Which sensor triggered */
    uint8_t  sensor_type;                   /* Sensor type */
    uint8_t  old_status;                    /* Previous status */
    uint8_t  new_status;                    /* New status (what triggered) */
    int32_t  value;                         /* Value that triggered alert */
    int32_t  threshold;                     /* Threshold that was crossed */
    uint32_t timestamp;                     /* When alert occurred */
};

/*
 * All sensors reading (bulk read)
 */
struct bmc_all_sensors {
    uint8_t  count;                         /* Number of valid sensors */
    uint8_t  reserved[3];                   /* Padding */
    struct bmc_sensor_reading sensors[BMC_MAX_SENSORS];
};

/*
 * Driver status and statistics
 */
struct bmc_driver_status {
    uint32_t poll_count;                    /* Number of sensor polls */
    uint32_t alert_count;                   /* Number of alerts generated */
    uint32_t poll_interval_ms;              /* Current poll interval */
    uint8_t  alert_enabled;                 /* Alert monitoring active */
    uint8_t  sensor_count;                  /* Number of configured sensors */
    uint8_t  reserved[2];                   /* Padding */
};

/* ============================================
 * ioctl Command Definitions
 * ============================================ */

/*
 * Read single sensor
 * Input:  sensor_id in struct
 * Output: filled bmc_sensor_reading
 */
#define BMC_IOCTL_READ_SENSOR     _IOWR(BMC_IOCTL_MAGIC, 0, struct bmc_sensor_reading)

/*
 * Read all sensors at once
 * Output: filled bmc_all_sensors
 */
#define BMC_IOCTL_READ_ALL        _IOR(BMC_IOCTL_MAGIC, 1, struct bmc_all_sensors)

/*
 * Set threshold for a sensor
 * Input: bmc_threshold_config
 */
#define BMC_IOCTL_SET_THRESHOLD   _IOW(BMC_IOCTL_MAGIC, 2, struct bmc_threshold_config)

/*
 * Get threshold for a sensor
 * Input:  sensor_id in struct
 * Output: filled bmc_threshold_config
 */
#define BMC_IOCTL_GET_THRESHOLD   _IOWR(BMC_IOCTL_MAGIC, 3, struct bmc_threshold_config)

/*
 * Enable/disable alert monitoring
 * Arg: 1 = enable, 0 = disable
 */
#define BMC_IOCTL_ENABLE_ALERT    _IO(BMC_IOCTL_MAGIC, 4)
#define BMC_IOCTL_DISABLE_ALERT   _IO(BMC_IOCTL_MAGIC, 5)

/*
 * Set polling interval (in milliseconds)
 * Arg: interval in ms (minimum 100ms)
 */
#define BMC_IOCTL_SET_POLL_INTERVAL _IOW(BMC_IOCTL_MAGIC, 6, uint32_t)

/*
 * Get driver status
 * Output: bmc_driver_status
 */
#define BMC_IOCTL_GET_STATUS      _IOR(BMC_IOCTL_MAGIC, 7, struct bmc_driver_status)

/*
 * Reset driver to defaults
 */
#define BMC_IOCTL_RESET           _IO(BMC_IOCTL_MAGIC, 8)

/* ============================================
 * Version and Device Info
 * ============================================ */

#define BMC_DRIVER_VERSION        "1.0.0"
#define BMC_DEVICE_NAME           "bmc_sensor"
#define BMC_CLASS_NAME            "bmc_class"

/* Default poll interval: 1 second */
#define BMC_DEFAULT_POLL_INTERVAL_MS  1000

/* Minimum poll interval: 100ms */
#define BMC_MIN_POLL_INTERVAL_MS      100

#endif /* BMC_IOCTL_H */
