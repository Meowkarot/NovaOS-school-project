#include <stdbool.h>
#include <stdint.h>

#include "pci.h"

#define PCI_CONFIG_ADDRESS_PORT 0x0cf8u
#define PCI_CONFIG_DATA_PORT 0x0cfcu

static struct pci_device_info devices[PCI_DEVICE_CAPACITY];
static uint32_t device_count;
static bool inventory_truncated;

static void outl(uint16_t port, uint32_t value) {
    __asm__ volatile ("outl %0, %1" :: "a"(value), "Nd"(port) : "memory");
}

static uint32_t inl(uint16_t port) {
    uint32_t value;
    __asm__ volatile ("inl %1, %0" : "=a"(value) : "Nd"(port) : "memory");
    return value;
}

static uint32_t read_config32(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset) {
    uint32_t address = 0x80000000u
        | ((uint32_t)bus << 16)
        | ((uint32_t)slot << 11)
        | ((uint32_t)function << 8)
        | ((uint32_t)offset & 0xfcu);

    outl(PCI_CONFIG_ADDRESS_PORT, address);
    return inl(PCI_CONFIG_DATA_PORT);
}

static void record_function(uint8_t bus, uint8_t slot, uint8_t function, uint32_t identity) {
    uint16_t vendor_id = (uint16_t)identity;
    if (vendor_id == 0xffffu) return;

    if (device_count >= PCI_DEVICE_CAPACITY) {
        inventory_truncated = true;
        return;
    }

    uint32_t class_info = read_config32(bus, slot, function, 0x08u);
    struct pci_device_info *device = &devices[device_count++];
    device->bus = bus;
    device->slot = slot;
    device->function = function;
    device->vendor_id = vendor_id;
    device->device_id = (uint16_t)(identity >> 16);
    device->programming_interface = (uint8_t)(class_info >> 8);
    device->subclass = (uint8_t)(class_info >> 16);
    device->class_code = (uint8_t)(class_info >> 24);
}

uint32_t pci_scan(void) {
    device_count = 0u;
    inventory_truncated = false;

    for (uint32_t bus = 0; bus < 256u; bus++) {
        for (uint32_t slot = 0; slot < 32u; slot++) {
            uint32_t identity = read_config32((uint8_t)bus, (uint8_t)slot, 0u, 0u);
            if ((uint16_t)identity == 0xffffu) continue;

            record_function((uint8_t)bus, (uint8_t)slot, 0u, identity);
            uint32_t header = read_config32((uint8_t)bus, (uint8_t)slot, 0u, 0x0cu);
            if ((header & 0x00800000u) == 0u) continue;

            for (uint32_t function = 1; function < 8u; function++) {
                identity = read_config32((uint8_t)bus, (uint8_t)slot, (uint8_t)function, 0u);
                if ((uint16_t)identity != 0xffffu) {
                    record_function((uint8_t)bus, (uint8_t)slot, (uint8_t)function, identity);
                }
            }
        }
    }

    return device_count;
}

uint32_t pci_device_count(void) {
    return device_count;
}

bool pci_inventory_truncated(void) {
    return inventory_truncated;
}

const struct pci_device_info *pci_device_at(uint32_t index) {
    if (index >= device_count) return 0;
    return &devices[index];
}
