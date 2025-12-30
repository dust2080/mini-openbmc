/*
 * bmc_test_app.c - User space application to test BMC sensor driver
 * 
 * This program demonstrates how to use the BMC sensor driver:
 *   - Read sensor values via ioctl
 *   - Configure thresholds
 *   - Monitor alerts via poll()
 * 
 * Usage:
 *   ./bmc_test_app           # Run all tests
 *   ./bmc_test_app monitor   # Monitor for alerts continuously
 *   ./bmc_test_app stress    # Stress test with low thresholds
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/poll.h>
#include <errno.h>
#include <signal.h>
#include <time.h>

#include "bmc_ioctl.h"

#define DEVICE_PATH "/dev/bmc_sensor"

/* Global flag for signal handling */
static volatile int running = 1;

/* Signal handler for graceful shutdown */
static void signal_handler(int sig)
{
    (void)sig;
    running = 0;
    printf("\nShutdown requested...\n");
}

/* ============================================
 * Helper Functions
 * ============================================ */

/*
 * Get sensor type name
 */
static const char *get_sensor_type_name(uint8_t type)
{
    switch (type) {
    case BMC_SENSOR_TYPE_TEMP:    return "Temperature";
    case BMC_SENSOR_TYPE_FAN:     return "Fan";
    case BMC_SENSOR_TYPE_VOLTAGE: return "Voltage";
    case BMC_SENSOR_TYPE_CURRENT: return "Current";
    case BMC_SENSOR_TYPE_POWER:   return "Power";
    default:                      return "Unknown";
    }
}

/*
 * Get status name
 */
static const char *get_status_name(uint8_t status)
{
    switch (status) {
    case BMC_STATUS_OK:            return "OK";
    case BMC_STATUS_WARNING_LOW:   return "WARNING_LOW";
    case BMC_STATUS_WARNING_HIGH:  return "WARNING_HIGH";
    case BMC_STATUS_CRITICAL_LOW:  return "CRITICAL_LOW";
    case BMC_STATUS_CRITICAL_HIGH: return "CRITICAL_HIGH";
    case BMC_STATUS_UNAVAILABLE:   return "UNAVAILABLE";
    default:                       return "UNKNOWN";
    }
}

/*
 * Format sensor value based on type
 */
static void format_sensor_value(uint8_t type, int32_t value, char *buf, size_t len)
{
    switch (type) {
    case BMC_SENSOR_TYPE_TEMP:
        snprintf(buf, len, "%.2f°C", value / 1000.0);
        break;
    case BMC_SENSOR_TYPE_FAN:
        snprintf(buf, len, "%d RPM", value);
        break;
    case BMC_SENSOR_TYPE_VOLTAGE:
        snprintf(buf, len, "%.3fV", value / 1000.0);
        break;
    case BMC_SENSOR_TYPE_CURRENT:
        snprintf(buf, len, "%.3fA", value / 1000.0);
        break;
    case BMC_SENSOR_TYPE_POWER:
        snprintf(buf, len, "%.3fW", value / 1000.0);
        break;
    default:
        snprintf(buf, len, "%d", value);
        break;
    }
}

/*
 * Print a sensor reading
 */
static void print_sensor_reading(const struct bmc_sensor_reading *reading)
{
    char value_str[32];
    format_sensor_value(reading->sensor_type, reading->value, value_str, sizeof(value_str));
    
    printf("  [%u] %-12s %-12s  %-12s  Status: %s\n",
           reading->sensor_id,
           reading->name,
           get_sensor_type_name(reading->sensor_type),
           value_str,
           get_status_name(reading->status));
}

/*
 * Print threshold configuration
 */
static void print_threshold(const struct bmc_threshold_config *threshold, uint8_t type)
{
    char buf[32];
    
    printf("  Thresholds for sensor %u:\n", threshold->sensor_id);
    
    format_sensor_value(type, threshold->critical_low, buf, sizeof(buf));
    printf("    Critical Low:  %s\n", buf);
    
    format_sensor_value(type, threshold->warning_low, buf, sizeof(buf));
    printf("    Warning Low:   %s\n", buf);
    
    format_sensor_value(type, threshold->warning_high, buf, sizeof(buf));
    printf("    Warning High:  %s\n", buf);
    
    format_sensor_value(type, threshold->critical_high, buf, sizeof(buf));
    printf("    Critical High: %s\n", buf);
}

/* ============================================
 * Test Functions
 * ============================================ */

/*
 * Test 1: Read all sensors
 */
static int test_read_all_sensors(int fd)
{
    struct bmc_all_sensors all;
    int i;
    
    printf("\n========================================\n");
    printf("Test 1: Read All Sensors\n");
    printf("========================================\n");
    
    if (ioctl(fd, BMC_IOCTL_READ_ALL, &all) < 0) {
        perror("BMC_IOCTL_READ_ALL failed");
        return -1;
    }
    
    printf("Found %u sensors:\n\n", all.count);
    printf("  ID   Name         Type          Value         Status\n");
    printf("  ---- ------------ ------------ ------------ ------------\n");
    
    for (i = 0; i < all.count; i++) {
        print_sensor_reading(&all.sensors[i]);
    }
    
    printf("\n✓ Read all sensors successfully\n");
    return 0;
}

/*
 * Test 2: Read single sensor
 */
static int test_read_single_sensor(int fd)
{
    struct bmc_sensor_reading reading;
    
    printf("\n========================================\n");
    printf("Test 2: Read Single Sensor (CPU_Temp)\n");
    printf("========================================\n");
    
    reading.sensor_id = 0;  /* CPU_Temp */
    
    if (ioctl(fd, BMC_IOCTL_READ_SENSOR, &reading) < 0) {
        perror("BMC_IOCTL_READ_SENSOR failed");
        return -1;
    }
    
    print_sensor_reading(&reading);
    
    printf("\n✓ Read single sensor successfully\n");
    return 0;
}

/*
 * Test 3: Get and display thresholds
 */
static int test_get_thresholds(int fd)
{
    struct bmc_threshold_config threshold;
    struct bmc_sensor_reading reading;
    
    printf("\n========================================\n");
    printf("Test 3: Get Threshold Configuration\n");
    printf("========================================\n");
    
    /* Get CPU_Temp thresholds */
    threshold.sensor_id = 0;
    reading.sensor_id = 0;
    
    if (ioctl(fd, BMC_IOCTL_READ_SENSOR, &reading) < 0) {
        perror("BMC_IOCTL_READ_SENSOR failed");
        return -1;
    }
    
    if (ioctl(fd, BMC_IOCTL_GET_THRESHOLD, &threshold) < 0) {
        perror("BMC_IOCTL_GET_THRESHOLD failed");
        return -1;
    }
    
    print_threshold(&threshold, reading.sensor_type);
    
    printf("\n✓ Get thresholds successfully\n");
    return 0;
}

/*
 * Test 4: Set custom thresholds
 */
static int test_set_thresholds(int fd)
{
    struct bmc_threshold_config threshold;
    
    printf("\n========================================\n");
    printf("Test 4: Set Custom Thresholds\n");
    printf("========================================\n");
    
    /* Set tighter thresholds for CPU_Temp to trigger alerts more easily */
    threshold.sensor_id = 0;
    threshold.warning_low = 40000;    /* 40°C */
    threshold.warning_high = 50000;   /* 50°C */
    threshold.critical_low = 35000;   /* 35°C */
    threshold.critical_high = 55000;  /* 55°C */
    
    printf("Setting new thresholds for CPU_Temp:\n");
    printf("  Warning:  40°C - 50°C\n");
    printf("  Critical: 35°C - 55°C\n");
    
    if (ioctl(fd, BMC_IOCTL_SET_THRESHOLD, &threshold) < 0) {
        perror("BMC_IOCTL_SET_THRESHOLD failed");
        return -1;
    }
    
    printf("\n✓ Set thresholds successfully\n");
    return 0;
}

/*
 * Test 5: Get driver status
 */
static int test_get_status(int fd)
{
    struct bmc_driver_status status;
    
    printf("\n========================================\n");
    printf("Test 5: Get Driver Status\n");
    printf("========================================\n");
    
    if (ioctl(fd, BMC_IOCTL_GET_STATUS, &status) < 0) {
        perror("BMC_IOCTL_GET_STATUS failed");
        return -1;
    }
    
    printf("Driver Status:\n");
    printf("  Sensor Count:   %u\n", status.sensor_count);
    printf("  Poll Interval:  %u ms\n", status.poll_interval_ms);
    printf("  Alert Enabled:  %s\n", status.alert_enabled ? "Yes" : "No");
    printf("  Poll Count:     %u\n", status.poll_count);
    printf("  Alert Count:    %u\n", status.alert_count);
    
    printf("\n✓ Get status successfully\n");
    return 0;
}

/*
 * Test 6: Enable alerts and wait for one
 */
static int test_alert_monitoring(int fd)
{
    struct pollfd pfd;
    struct bmc_alert_event alert;
    char value_str[32];
    int ret;
    
    printf("\n========================================\n");
    printf("Test 6: Alert Monitoring (5 second timeout)\n");
    printf("========================================\n");
    
    /* Enable alerts */
    if (ioctl(fd, BMC_IOCTL_ENABLE_ALERT, NULL) < 0) {
        perror("BMC_IOCTL_ENABLE_ALERT failed");
        return -1;
    }
    
    printf("Alert monitoring enabled.\n");
    printf("Waiting for alert (5 seconds)...\n");
    
    pfd.fd = fd;
    pfd.events = POLLIN;
    
    ret = poll(&pfd, 1, 5000);  /* 5 second timeout */
    
    if (ret < 0) {
        perror("poll failed");
        ioctl(fd, BMC_IOCTL_DISABLE_ALERT, NULL);
        return -1;
    }
    
    if (ret == 0) {
        printf("No alert received (timeout).\n");
        printf("This is normal if sensor values are within thresholds.\n");
    } else {
        /* Read the alert */
        if (read(fd, &alert, sizeof(alert)) == sizeof(alert)) {
            format_sensor_value(alert.sensor_type, alert.value, value_str, sizeof(value_str));
            
            printf("\n🚨 ALERT RECEIVED!\n");
            printf("  Sensor ID:   %u\n", alert.sensor_id);
            printf("  Type:        %s\n", get_sensor_type_name(alert.sensor_type));
            printf("  Value:       %s\n", value_str);
            printf("  Old Status:  %s\n", get_status_name(alert.old_status));
            printf("  New Status:  %s\n", get_status_name(alert.new_status));
        }
    }
    
    /* Disable alerts */
    ioctl(fd, BMC_IOCTL_DISABLE_ALERT, NULL);
    
    printf("\n✓ Alert monitoring test complete\n");
    return 0;
}

/*
 * Test 7: Reset driver
 */
static int test_reset(int fd)
{
    printf("\n========================================\n");
    printf("Test 7: Reset Driver\n");
    printf("========================================\n");
    
    if (ioctl(fd, BMC_IOCTL_RESET, NULL) < 0) {
        perror("BMC_IOCTL_RESET failed");
        return -1;
    }
    
    printf("✓ Driver reset to defaults\n");
    return 0;
}

/* ============================================
 * Continuous Monitoring Mode
 * ============================================ */

static int run_monitor_mode(int fd)
{
    struct pollfd pfd;
    struct bmc_alert_event alert;
    struct bmc_all_sensors all;
    char value_str[32];
    int ret, i;
    time_t now;
    char time_str[64];
    
    printf("\n========================================\n");
    printf("Continuous Monitoring Mode\n");
    printf("Press Ctrl+C to exit\n");
    printf("========================================\n\n");
    
    /* Set up signal handler */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    /* Enable alerts */
    if (ioctl(fd, BMC_IOCTL_ENABLE_ALERT, NULL) < 0) {
        perror("BMC_IOCTL_ENABLE_ALERT failed");
        return -1;
    }
    
    pfd.fd = fd;
    pfd.events = POLLIN;
    
    while (running) {
        /* Print current sensor values */
        now = time(NULL);
        strftime(time_str, sizeof(time_str), "%H:%M:%S", localtime(&now));
        
        if (ioctl(fd, BMC_IOCTL_READ_ALL, &all) == 0) {
            printf("\r[%s] ", time_str);
            for (i = 0; i < all.count && i < 5; i++) {
                format_sensor_value(all.sensors[i].sensor_type,
                                   all.sensors[i].value,
                                   value_str, sizeof(value_str));
                printf("%s: %s  ", all.sensors[i].name, value_str);
            }
            fflush(stdout);
        }
        
        /* Check for alerts (non-blocking with short timeout) */
        ret = poll(&pfd, 1, 1000);
        
        if (ret > 0 && (pfd.revents & POLLIN)) {
            if (read(fd, &alert, sizeof(alert)) == sizeof(alert)) {
                format_sensor_value(alert.sensor_type, alert.value, value_str, sizeof(value_str));
                
                printf("\n\n🚨 ALERT: %s changed from %s to %s (value: %s)\n\n",
                       get_sensor_type_name(alert.sensor_type),
                       get_status_name(alert.old_status),
                       get_status_name(alert.new_status),
                       value_str);
            }
        }
    }
    
    /* Disable alerts before exit */
    ioctl(fd, BMC_IOCTL_DISABLE_ALERT, NULL);
    
    printf("\nMonitoring stopped.\n");
    return 0;
}

/* ============================================
 * Stress Test Mode
 * ============================================ */

static int run_stress_test(int fd)
{
    struct bmc_threshold_config threshold;
    struct pollfd pfd;
    struct bmc_alert_event alert;
    char value_str[32];
    int alert_count = 0;
    int ret;
    
    printf("\n========================================\n");
    printf("Stress Test Mode\n");
    printf("Setting very tight thresholds to trigger alerts\n");
    printf("Press Ctrl+C to exit\n");
    printf("========================================\n\n");
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    /* Set very tight thresholds on all sensors */
    for (int i = 0; i < 5; i++) {
        threshold.sensor_id = i;
        
        /* These thresholds are intentionally impossible to meet */
        threshold.warning_low = 999999;
        threshold.warning_high = -999999;
        threshold.critical_low = 999999;
        threshold.critical_high = -999999;
        
        ioctl(fd, BMC_IOCTL_SET_THRESHOLD, &threshold);
    }
    
    printf("Thresholds set to trigger alerts on any change.\n");
    printf("Waiting for alerts...\n\n");
    
    /* Enable alerts */
    ioctl(fd, BMC_IOCTL_ENABLE_ALERT, NULL);
    
    pfd.fd = fd;
    pfd.events = POLLIN;
    
    while (running && alert_count < 20) {
        ret = poll(&pfd, 1, 2000);
        
        if (ret > 0 && (pfd.revents & POLLIN)) {
            if (read(fd, &alert, sizeof(alert)) == sizeof(alert)) {
                alert_count++;
                format_sensor_value(alert.sensor_type, alert.value, value_str, sizeof(value_str));
                
                printf("[%2d] Alert: sensor %u, %s -> %s, value: %s\n",
                       alert_count,
                       alert.sensor_id,
                       get_status_name(alert.old_status),
                       get_status_name(alert.new_status),
                       value_str);
            }
        }
    }
    
    ioctl(fd, BMC_IOCTL_DISABLE_ALERT, NULL);
    ioctl(fd, BMC_IOCTL_RESET, NULL);  /* Reset to defaults */
    
    printf("\nStress test complete. Received %d alerts.\n", alert_count);
    return 0;
}

/* ============================================
 * Main Function
 * ============================================ */

int main(int argc, char *argv[])
{
    int fd;
    int test_count = 0;
    int test_passed = 0;
    
    printf("========================================\n");
    printf("Mini OpenBMC Test Application\n");
    printf("========================================\n");
    
    /* Open device */
    printf("\nOpening device %s...\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        perror("Failed to open device");
        printf("\nMake sure the driver is loaded:\n");
        printf("  sudo insmod bmc_sensor_driver.ko\n");
        printf("  ls -l /dev/bmc_sensor\n");
        return EXIT_FAILURE;
    }
    printf("✓ Device opened successfully (fd=%d)\n", fd);
    
    /* Check for special modes */
    if (argc > 1) {
        if (strcmp(argv[1], "monitor") == 0) {
            run_monitor_mode(fd);
            close(fd);
            return EXIT_SUCCESS;
        }
        if (strcmp(argv[1], "stress") == 0) {
            run_stress_test(fd);
            close(fd);
            return EXIT_SUCCESS;
        }
    }
    
    /* Run all tests */
    #define RUN_TEST(test_func) do { \
        test_count++; \
        if (test_func(fd) == 0) { \
            test_passed++; \
        } \
    } while(0)
    
    RUN_TEST(test_read_all_sensors);
    RUN_TEST(test_read_single_sensor);
    RUN_TEST(test_get_thresholds);
    RUN_TEST(test_set_thresholds);
    RUN_TEST(test_get_status);
    RUN_TEST(test_alert_monitoring);
    RUN_TEST(test_reset);
    
    /* Summary */
    printf("\n========================================\n");
    printf("Test Summary\n");
    printf("========================================\n");
    printf("Total tests:  %d\n", test_count);
    printf("Passed:       %d\n", test_passed);
    printf("Failed:       %d\n", test_count - test_passed);
    
    if (test_passed == test_count) {
        printf("\n✓ All tests passed!\n");
    } else {
        printf("\n✗ Some tests failed!\n");
    }
    
    printf("\nAdditional modes:\n");
    printf("  ./bmc_test_app monitor  - Continuous monitoring\n");
    printf("  ./bmc_test_app stress   - Stress test with alerts\n");
    
    close(fd);
    return (test_passed == test_count) ? EXIT_SUCCESS : EXIT_FAILURE;
}
