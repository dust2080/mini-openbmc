/*
 * bmc_sensor_driver.c - BMC Sensor Driver with threshold alerting
 * 
 * This driver demonstrates a mini OpenBMC-style sensor monitoring system.
 * It combines techniques from:
 *   - Module 03: ioctl control for sensor read/config
 *   - Module 04: poll() for async alert notification
 *   - Module 05: Timer-based periodic sensor polling
 * 
 * Features:
 *   - Multiple virtual sensors (temp, fan, voltage)
 *   - Configurable thresholds with alert generation
 *   - poll() support for non-blocking alert monitoring
 *   - Simulated sensor values with realistic variations
 * 
 * Author: Jeff
 * License: GPL
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/wait.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/random.h>

#include "bmc_ioctl.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Jeff");
MODULE_DESCRIPTION("Mini OpenBMC Sensor Driver");
MODULE_VERSION(BMC_DRIVER_VERSION);

/* ============================================
 * Internal Sensor State
 * ============================================ */

/*
 * Internal sensor structure with threshold tracking
 */
struct bmc_sensor {
    struct bmc_sensor_reading reading;      /* Current reading */
    struct bmc_threshold_config threshold;  /* Threshold config */
    int32_t base_value;                     /* Base value for simulation */
    int32_t variation;                      /* Max random variation */
};

/*
 * Driver state structure
 */
struct bmc_device {
    /* Device registration */
    dev_t dev_num;
    struct cdev cdev;
    struct class *class;
    struct device *device;
    
    /* Sensors */
    struct bmc_sensor sensors[BMC_MAX_SENSORS];
    uint8_t sensor_count;
    
    /* Alert system */
    wait_queue_head_t alert_queue;
    struct bmc_alert_event pending_alert;
    bool alert_pending;
    bool alert_enabled;
    
    /* Polling timer */
    struct timer_list poll_timer;
    uint32_t poll_interval_ms;
    
    /* Statistics */
    uint32_t poll_count;
    uint32_t alert_count;
    
    /* Synchronization */
    struct mutex lock;
};

static struct bmc_device *bmc_dev;

/* ============================================
 * Sensor Simulation
 * ============================================ */

/*
 * Initialize default sensors
 * Creates a realistic set of BMC sensors
 */
static void init_default_sensors(struct bmc_device *dev)
{
    struct bmc_sensor *s;
    
    dev->sensor_count = 5;
    
    /* Sensor 0: CPU Temperature */
    s = &dev->sensors[0];
    s->reading.sensor_id = 0;
    s->reading.sensor_type = BMC_SENSOR_TYPE_TEMP;
    s->reading.status = BMC_STATUS_OK;
    strscpy(s->reading.name, "CPU_Temp", BMC_SENSOR_NAME_LEN);
    s->base_value = 45000;      /* 45.0°C base */
    s->variation = 5000;        /* ±5°C variation */
    s->threshold.sensor_id = 0;
    s->threshold.warning_low = 10000;    /* 10°C */
    s->threshold.warning_high = 75000;   /* 75°C */
    s->threshold.critical_low = 5000;    /* 5°C */
    s->threshold.critical_high = 90000;  /* 90°C */
    
    /* Sensor 1: System Fan */
    s = &dev->sensors[1];
    s->reading.sensor_id = 1;
    s->reading.sensor_type = BMC_SENSOR_TYPE_FAN;
    s->reading.status = BMC_STATUS_OK;
    strscpy(s->reading.name, "System_Fan", BMC_SENSOR_NAME_LEN);
    s->base_value = 3000;       /* 3000 RPM base */
    s->variation = 500;         /* ±500 RPM variation */
    s->threshold.sensor_id = 1;
    s->threshold.warning_low = 1000;     /* 1000 RPM */
    s->threshold.warning_high = 6000;    /* 6000 RPM */
    s->threshold.critical_low = 500;     /* 500 RPM */
    s->threshold.critical_high = 7000;   /* 7000 RPM */
    
    /* Sensor 2: 12V Rail */
    s = &dev->sensors[2];
    s->reading.sensor_id = 2;
    s->reading.sensor_type = BMC_SENSOR_TYPE_VOLTAGE;
    s->reading.status = BMC_STATUS_OK;
    strscpy(s->reading.name, "P12V", BMC_SENSOR_NAME_LEN);
    s->base_value = 12000;      /* 12.000V */
    s->variation = 200;         /* ±0.2V variation */
    s->threshold.sensor_id = 2;
    s->threshold.warning_low = 11400;    /* 11.4V */
    s->threshold.warning_high = 12600;   /* 12.6V */
    s->threshold.critical_low = 11000;   /* 11.0V */
    s->threshold.critical_high = 13000;  /* 13.0V */
    
    /* Sensor 3: 5V Rail */
    s = &dev->sensors[3];
    s->reading.sensor_id = 3;
    s->reading.sensor_type = BMC_SENSOR_TYPE_VOLTAGE;
    s->reading.status = BMC_STATUS_OK;
    strscpy(s->reading.name, "P5V", BMC_SENSOR_NAME_LEN);
    s->base_value = 5000;       /* 5.000V */
    s->variation = 100;         /* ±0.1V variation */
    s->threshold.sensor_id = 3;
    s->threshold.warning_low = 4750;     /* 4.75V */
    s->threshold.warning_high = 5250;    /* 5.25V */
    s->threshold.critical_low = 4500;    /* 4.5V */
    s->threshold.critical_high = 5500;   /* 5.5V */
    
    /* Sensor 4: 3.3V Rail */
    s = &dev->sensors[4];
    s->reading.sensor_id = 4;
    s->reading.sensor_type = BMC_SENSOR_TYPE_VOLTAGE;
    s->reading.status = BMC_STATUS_OK;
    strscpy(s->reading.name, "P3V3", BMC_SENSOR_NAME_LEN);
    s->base_value = 3300;       /* 3.300V */
    s->variation = 50;          /* ±0.05V variation */
    s->threshold.sensor_id = 4;
    s->threshold.warning_low = 3135;     /* 3.135V (−5%) */
    s->threshold.warning_high = 3465;    /* 3.465V (+5%) */
    s->threshold.critical_low = 2970;    /* 2.97V (−10%) */
    s->threshold.critical_high = 3630;   /* 3.63V (+10%) */
    
    pr_info("bmc_sensor: Initialized %u default sensors\n", dev->sensor_count);
}

/*
 * Update a sensor's simulated value
 * Adds realistic random variation to base value
 */
static void update_sensor_value(struct bmc_sensor *sensor)
{
    int32_t random_offset;
    
    /* Generate random offset within variation range */
    get_random_bytes(&random_offset, sizeof(random_offset));
    random_offset = (random_offset % (sensor->variation * 2 + 1)) - sensor->variation;
    
    sensor->reading.value = sensor->base_value + random_offset;
    sensor->reading.timestamp = jiffies;
}

/*
 * Check sensor against thresholds and update status
 * Returns true if status changed (alert needed)
 */
static bool check_sensor_threshold(struct bmc_sensor *sensor, 
                                   struct bmc_alert_event *alert)
{
    uint8_t old_status = sensor->reading.status;
    uint8_t new_status = BMC_STATUS_OK;
    int32_t value = sensor->reading.value;
    int32_t crossed_threshold = 0;
    
    /* Check thresholds in order of severity */
    if (value <= sensor->threshold.critical_low) {
        new_status = BMC_STATUS_CRITICAL_LOW;
        crossed_threshold = sensor->threshold.critical_low;
    } else if (value >= sensor->threshold.critical_high) {
        new_status = BMC_STATUS_CRITICAL_HIGH;
        crossed_threshold = sensor->threshold.critical_high;
    } else if (value <= sensor->threshold.warning_low) {
        new_status = BMC_STATUS_WARNING_LOW;
        crossed_threshold = sensor->threshold.warning_low;
    } else if (value >= sensor->threshold.warning_high) {
        new_status = BMC_STATUS_WARNING_HIGH;
        crossed_threshold = sensor->threshold.warning_high;
    }
    
    sensor->reading.status = new_status;
    
    /* Check if status changed */
    if (old_status != new_status) {
        alert->sensor_id = sensor->reading.sensor_id;
        alert->sensor_type = sensor->reading.sensor_type;
        alert->old_status = old_status;
        alert->new_status = new_status;
        alert->value = value;
        alert->threshold = crossed_threshold;
        alert->timestamp = jiffies;
        return true;
    }
    
    return false;
}

/* ============================================
 * Timer Callback (Sensor Polling)
 * ============================================ */

static void poll_timer_callback(struct timer_list *t)
{
    struct bmc_device *dev = from_timer(dev, t, poll_timer);
    struct bmc_alert_event alert;
    int i;
    bool should_alert = false;
    
    mutex_lock(&dev->lock);
    
    dev->poll_count++;
    
    /* Update all sensors */
    for (i = 0; i < dev->sensor_count; i++) {
        update_sensor_value(&dev->sensors[i]);
        
        /* Check thresholds if alert enabled */
        if (dev->alert_enabled && !dev->alert_pending) {
            if (check_sensor_threshold(&dev->sensors[i], &alert)) {
                dev->pending_alert = alert;
                dev->alert_pending = true;
                dev->alert_count++;
                should_alert = true;
                
                pr_info("bmc_sensor: ALERT! Sensor %s: status %u->%u, value=%d\n",
                        dev->sensors[i].reading.name,
                        alert.old_status, alert.new_status, alert.value);
            }
        }
    }
    
    mutex_unlock(&dev->lock);
    
    /* Wake up any waiting processes */
    if (should_alert) {
        wake_up_interruptible(&dev->alert_queue);
    }
    
    /* Re-arm timer */
    mod_timer(&dev->poll_timer, jiffies + msecs_to_jiffies(dev->poll_interval_ms));
}

/* ============================================
 * File Operations
 * ============================================ */

static int bmc_open(struct inode *inode, struct file *filp)
{
    filp->private_data = bmc_dev;
    pr_info("bmc_sensor: Device opened by process %d\n", current->pid);
    return 0;
}

static int bmc_release(struct inode *inode, struct file *filp)
{
    pr_info("bmc_sensor: Device closed by process %d\n", current->pid);
    return 0;
}

/*
 * read() - Returns pending alert event
 */
static ssize_t bmc_read(struct file *filp, char __user *buf,
                        size_t count, loff_t *ppos)
{
    struct bmc_device *dev = filp->private_data;
    struct bmc_alert_event alert;
    
    if (count < sizeof(struct bmc_alert_event))
        return -EINVAL;
    
    mutex_lock(&dev->lock);
    
    if (!dev->alert_pending) {
        mutex_unlock(&dev->lock);
        
        if (filp->f_flags & O_NONBLOCK)
            return -EAGAIN;
        
        /* Wait for alert */
        if (wait_event_interruptible(dev->alert_queue, dev->alert_pending))
            return -ERESTARTSYS;
        
        mutex_lock(&dev->lock);
    }
    
    /* Copy alert to user */
    alert = dev->pending_alert;
    dev->alert_pending = false;
    
    mutex_unlock(&dev->lock);
    
    if (copy_to_user(buf, &alert, sizeof(alert)))
        return -EFAULT;
    
    return sizeof(alert);
}

/*
 * poll() - Check for pending alerts
 */
static __poll_t bmc_poll(struct file *filp, poll_table *wait)
{
    struct bmc_device *dev = filp->private_data;
    __poll_t mask = 0;
    
    poll_wait(filp, &dev->alert_queue, wait);
    
    mutex_lock(&dev->lock);
    if (dev->alert_pending) {
        mask |= POLLIN | POLLRDNORM;
    }
    mutex_unlock(&dev->lock);
    
    return mask;
}

/*
 * ioctl() - Main control interface
 */
static long bmc_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    struct bmc_device *dev = filp->private_data;
    int ret = 0;
    struct bmc_sensor_reading reading;
    struct bmc_all_sensors all_sensors;
    struct bmc_threshold_config threshold;
    struct bmc_driver_status status;
    uint32_t interval;
    int i;
    
    mutex_lock(&dev->lock);
    
    switch (cmd) {
    case BMC_IOCTL_READ_SENSOR:
        /* Read single sensor */
        if (copy_from_user(&reading, (void __user *)arg, sizeof(reading))) {
            ret = -EFAULT;
            break;
        }
        
        if (reading.sensor_id >= dev->sensor_count) {
            ret = -EINVAL;
            break;
        }
        
        reading = dev->sensors[reading.sensor_id].reading;
        
        if (copy_to_user((void __user *)arg, &reading, sizeof(reading))) {
            ret = -EFAULT;
        }
        break;
        
    case BMC_IOCTL_READ_ALL:
        /* Read all sensors */
        all_sensors.count = dev->sensor_count;
        for (i = 0; i < dev->sensor_count; i++) {
            all_sensors.sensors[i] = dev->sensors[i].reading;
        }
        
        if (copy_to_user((void __user *)arg, &all_sensors, sizeof(all_sensors))) {
            ret = -EFAULT;
        }
        break;
        
    case BMC_IOCTL_SET_THRESHOLD:
        /* Set sensor threshold */
        if (copy_from_user(&threshold, (void __user *)arg, sizeof(threshold))) {
            ret = -EFAULT;
            break;
        }
        
        if (threshold.sensor_id >= dev->sensor_count) {
            ret = -EINVAL;
            break;
        }
        
        dev->sensors[threshold.sensor_id].threshold = threshold;
        pr_info("bmc_sensor: Threshold updated for sensor %u\n", threshold.sensor_id);
        break;
        
    case BMC_IOCTL_GET_THRESHOLD:
        /* Get sensor threshold */
        if (copy_from_user(&threshold, (void __user *)arg, sizeof(threshold))) {
            ret = -EFAULT;
            break;
        }
        
        if (threshold.sensor_id >= dev->sensor_count) {
            ret = -EINVAL;
            break;
        }
        
        threshold = dev->sensors[threshold.sensor_id].threshold;
        
        if (copy_to_user((void __user *)arg, &threshold, sizeof(threshold))) {
            ret = -EFAULT;
        }
        break;
        
    case BMC_IOCTL_ENABLE_ALERT:
        dev->alert_enabled = true;
        pr_info("bmc_sensor: Alert monitoring enabled\n");
        break;
        
    case BMC_IOCTL_DISABLE_ALERT:
        dev->alert_enabled = false;
        dev->alert_pending = false;
        pr_info("bmc_sensor: Alert monitoring disabled\n");
        break;
        
    case BMC_IOCTL_SET_POLL_INTERVAL:
        if (copy_from_user(&interval, (void __user *)arg, sizeof(interval))) {
            ret = -EFAULT;
            break;
        }
        
        if (interval < BMC_MIN_POLL_INTERVAL_MS) {
            pr_err("bmc_sensor: Poll interval %u too small (min: %u)\n",
                   interval, BMC_MIN_POLL_INTERVAL_MS);
            ret = -EINVAL;
            break;
        }
        
        dev->poll_interval_ms = interval;
        pr_info("bmc_sensor: Poll interval set to %u ms\n", interval);
        break;
        
    case BMC_IOCTL_GET_STATUS:
        status.poll_count = dev->poll_count;
        status.alert_count = dev->alert_count;
        status.poll_interval_ms = dev->poll_interval_ms;
        status.alert_enabled = dev->alert_enabled;
        status.sensor_count = dev->sensor_count;
        
        if (copy_to_user((void __user *)arg, &status, sizeof(status))) {
            ret = -EFAULT;
        }
        break;
        
    case BMC_IOCTL_RESET:
        /* Reset to defaults */
        dev->alert_enabled = false;
        dev->alert_pending = false;
        dev->poll_count = 0;
        dev->alert_count = 0;
        dev->poll_interval_ms = BMC_DEFAULT_POLL_INTERVAL_MS;
        init_default_sensors(dev);
        pr_info("bmc_sensor: Driver reset to defaults\n");
        break;
        
    default:
        pr_err("bmc_sensor: Unknown ioctl command 0x%x\n", cmd);
        ret = -ENOTTY;
        break;
    }
    
    mutex_unlock(&dev->lock);
    return ret;
}

/* File operations structure */
static const struct file_operations bmc_fops = {
    .owner = THIS_MODULE,
    .open = bmc_open,
    .release = bmc_release,
    .read = bmc_read,
    .poll = bmc_poll,
    .unlocked_ioctl = bmc_ioctl,
};

/* ============================================
 * Module Initialization
 * ============================================ */

static int __init bmc_sensor_init(void)
{
    int ret;
    
    pr_info("========================================\n");
    pr_info("Mini OpenBMC Sensor Driver v%s\n", BMC_DRIVER_VERSION);
    pr_info("========================================\n");
    
    /* Allocate device structure */
    bmc_dev = kzalloc(sizeof(struct bmc_device), GFP_KERNEL);
    if (!bmc_dev) {
        pr_err("bmc_sensor: Failed to allocate device structure\n");
        return -ENOMEM;
    }
    
    /* Initialize synchronization */
    mutex_init(&bmc_dev->lock);
    init_waitqueue_head(&bmc_dev->alert_queue);
    
    /* Initialize default state */
    bmc_dev->poll_interval_ms = BMC_DEFAULT_POLL_INTERVAL_MS;
    bmc_dev->alert_enabled = false;
    bmc_dev->alert_pending = false;
    
    /* Initialize sensors */
    init_default_sensors(bmc_dev);
    
    /* Allocate device number */
    ret = alloc_chrdev_region(&bmc_dev->dev_num, 0, 1, BMC_DEVICE_NAME);
    if (ret < 0) {
        pr_err("bmc_sensor: Failed to allocate device number\n");
        goto fail_alloc;
    }
    pr_info("bmc_sensor: Major=%d, Minor=%d\n",
            MAJOR(bmc_dev->dev_num), MINOR(bmc_dev->dev_num));
    
    /* Initialize cdev */
    cdev_init(&bmc_dev->cdev, &bmc_fops);
    bmc_dev->cdev.owner = THIS_MODULE;
    
    ret = cdev_add(&bmc_dev->cdev, bmc_dev->dev_num, 1);
    if (ret < 0) {
        pr_err("bmc_sensor: Failed to add cdev\n");
        goto fail_cdev;
    }
    
    /* Create device class */
    bmc_dev->class = class_create(BMC_CLASS_NAME);
    if (IS_ERR(bmc_dev->class)) {
        pr_err("bmc_sensor: Failed to create class\n");
        ret = PTR_ERR(bmc_dev->class);
        goto fail_class;
    }
    
    /* Create device node */
    bmc_dev->device = device_create(bmc_dev->class, NULL,
                                    bmc_dev->dev_num, NULL, BMC_DEVICE_NAME);
    if (IS_ERR(bmc_dev->device)) {
        pr_err("bmc_sensor: Failed to create device\n");
        ret = PTR_ERR(bmc_dev->device);
        goto fail_device;
    }
    
    /* Start polling timer */
    timer_setup(&bmc_dev->poll_timer, poll_timer_callback, 0);
    mod_timer(&bmc_dev->poll_timer, 
              jiffies + msecs_to_jiffies(bmc_dev->poll_interval_ms));
    
    pr_info("bmc_sensor: Device created at /dev/%s\n", BMC_DEVICE_NAME);
    pr_info("bmc_sensor: Poll interval: %u ms\n", bmc_dev->poll_interval_ms);
    pr_info("bmc_sensor: Sensors: %u configured\n", bmc_dev->sensor_count);
    pr_info("========================================\n");
    
    return 0;

fail_device:
    class_destroy(bmc_dev->class);
fail_class:
    cdev_del(&bmc_dev->cdev);
fail_cdev:
    unregister_chrdev_region(bmc_dev->dev_num, 1);
fail_alloc:
    kfree(bmc_dev);
    return ret;
}

/* ============================================
 * Module Cleanup
 * ============================================ */

static void __exit bmc_sensor_exit(void)
{
    pr_info("========================================\n");
    pr_info("bmc_sensor: Removing driver\n");
    
    /* Stop timer */
    del_timer_sync(&bmc_dev->poll_timer);
    
    /* Remove device */
    device_destroy(bmc_dev->class, bmc_dev->dev_num);
    class_destroy(bmc_dev->class);
    cdev_del(&bmc_dev->cdev);
    unregister_chrdev_region(bmc_dev->dev_num, 1);
    
    pr_info("bmc_sensor: Statistics:\n");
    pr_info("  Poll count:  %u\n", bmc_dev->poll_count);
    pr_info("  Alert count: %u\n", bmc_dev->alert_count);
    
    kfree(bmc_dev);
    
    pr_info("bmc_sensor: Driver removed\n");
    pr_info("========================================\n");
}

module_init(bmc_sensor_init);
module_exit(bmc_sensor_exit);
