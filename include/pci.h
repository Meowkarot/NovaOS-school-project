#ifndef NOVA_PCI_H
#define NOVA_PCI_H

#include <stdbool.h>
#include <stdint.h>

#define PCI_DEVICE_CAPACITY 128u

struct pci_device_info {
    uint8_t bus;
    uint8_t slot;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t class_code;
    uint8_t subclass;
    uint8_t programming_interface;
};

uint32_t pci_scan(void);
uint32_t pci_device_count(void);
bool pci_inventory_truncated(void);
const struct pci_device_info *pci_device_at(uint32_t index);

#endif
