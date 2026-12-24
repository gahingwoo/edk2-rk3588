// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * UsbDevicePort.c of the RK3588 over a made-up board. What must hold:
 *
 *  - Entering: a DisplayPort monitor on the port says no before anything has
 *    changed; the USB host driver lets go before the port changes; our 5 V is
 *    off before the port shows itself as a device, or two supplies meet.
 *  - Connecting: the USB 3 PHY first, for the way round the plug is, then the
 *    controller's reset, "VBUS valid" last. A PHY that does not start leaves
 *    USB 2, with the PHY off. High speed only never starts it.
 *  - The plug keeps its side while VBUS is there, and is asked again after
 *    it was out.
 *  - Nothing is offered by an image without the mode or a board without the
 *    port, and nothing to an installer without a board ID.
 *  - The regions a PC must not write are the ones edk2-extras'
 *    usb-disk-auto.py puts on the TaishanPi 4M's card.
 */
#include <stdarg.h>
#include "shim.h"
#include "UsbDevicePortProtocol.h"
#include "UsbDiskAutoProtocol.h"

EFI_GUID gExtrasUsbDevicePortProtocolGuid, gExtrasUsbDiskPlatformProtocolGuid;
#include "UsbDevicePort.c"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char log_[512];
static void say(const char *w) { strcat(log_, w); strcat(log_, " "); }
#define LOG_IS(want) CHECK(strcmp(log_, want) == 0, "got \"%s\", want \"%s\"", log_, want)

/* The board. */
EFI_GUID gEdkiiNonDiscoverableDeviceProtocolGuid, gEfiPciIoProtocolGuid, gRockchipResetTypeMaskromGuid;
EFI_HANDLE gImageHandle = &gImageHandle;
UINT32 PcdUsbDiskBoardIdValue = 0x35880001;
BOOLEAN PcdUsbDiskModeValue = TRUE;
static int has_port = 1, dp_runs, host_keeps, phy_fails, chip_fails, i2c_fails, core_fails;
static BOOLEAN attached;
static FUSB302_ORIENTATION side;
static UDP_TYPEC_MAP map;
static EXTRAS_USB_DEVICE_PORT_PROTOCOL *port;
static EXTRAS_USB_DISK_PLATFORM_PROTOCOL *plat;

static VOID pins(VOID) { say("pins"); }
static VOID vbus(BOOLEAN on) { say(on ? "5V-on" : "5V-off"); }
static USBC_PORT board_port = { { "test" }, pins, vbus };
CONST USBC_PORT *UsbcPortGet(UINT32 Id) { return (has_port && Id == 0) ? &board_port : NULL; }
BOOLEAN Fusb302SinkEnter(CONST FUSB302_BUS *b) { say("Rd"); return !chip_fails; }
BOOLEAN Fusb302SinkState(CONST FUSB302_BUS *b, BOOLEAN *a, FUSB302_ORIENTATION *o) { *a = attached; *o = side; return !i2c_fails; }
VOID OtpReadId(UINT8 Id[16]) { for (int i = 0; i < 16; i++) Id[i] = i; }
VOID MicroSecondDelay(UINTN Us) { }
UINT32 MmioRead32(UINTN A) { return 0; }

EFI_STATUS UsbcDpRelease(UINT32 Id) { say("dp-release"); return dp_runs ? EFI_ACCESS_DENIED : EFI_SUCCESS; }
EFI_STATUS UsbDpPhyDeviceModeOn(UINT32 Id, CONST UDP_TYPEC_MAP *M) { say("phy-on"); map = *M; return phy_fails ? EFI_DEVICE_ERROR : EFI_SUCCESS; }
VOID UsbDpPhyDeviceModeOff(UINT32 Id) { say("phy-off"); }
VOID UsbDpPhySetVbusValid(UINT32 Id, BOOLEAN V) { say(V ? "valid" : "not-valid"); }

static EFI_STATUS core(NON_DISCOVERABLE_DEVICE *d);
static EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR res[2] = { { 0xFC400000 }, { 0xFC000000 } };
static NON_DISCOVERABLE_DEVICE dev[2] = { { &res[0], core }, { &res[1], core } };
static int drd0 = 1;
static EFI_STATUS core(NON_DISCOVERABLE_DEVICE *d) { say(d == &dev[1] ? "core" : "WRONG-core"); return core_fails ? EFI_DEVICE_ERROR : EFI_SUCCESS; }

static EFI_STATUS locate(int t, EFI_GUID *g, VOID *k, UINTN *n, EFI_HANDLE **h)
{
    *n = drd0 ? 2 : 1;
    *h = malloc(2 * sizeof(EFI_HANDLE));
    (*h)[0] = &dev[0];
    (*h)[1] = &dev[1];
    return EFI_SUCCESS;
}
static EFI_STATUS handle(EFI_HANDLE h, EFI_GUID *g, VOID **i) { *i = h; return EFI_SUCCESS; }
static EFI_STATUS open_(EFI_HANDLE h, EFI_GUID *g, VOID **i, EFI_HANDLE a, EFI_HANDLE c, UINT32 how)
{
    CHECK(h == &dev[1] && g == &gEfiPciIoProtocolGuid, "the wrong controller");
    CHECK(how == (EFI_OPEN_PROTOCOL_BY_DRIVER | EFI_OPEN_PROTOCOL_EXCLUSIVE), "the host driver could come back");
    say("host-stop");
    return host_keeps ? EFI_ACCESS_DENIED : EFI_SUCCESS;
}
static EFI_STATUS install(EFI_HANDLE *h, ...)
{
    va_list v;
    EFI_GUID *g;
    va_start(v, h);
    while ((g = va_arg(v, EFI_GUID *)) != NULL) {
        VOID *i = va_arg(v, VOID *);
        if (g == &gExtrasUsbDevicePortProtocolGuid) port = i;
        if (g == &gExtrasUsbDiskPlatformProtocolGuid) plat = i;
    }
    va_end(v);
    *h = &port;
    return EFI_SUCCESS;
}
static EFI_BOOT_SERVICES bs = { locate, handle, open_, install };
EFI_BOOT_SERVICES *gBS = &bs;

static EFI_STATUS enter(void) { log_[0] = 0; return port->Enter(port); }
static EFI_STATUS connect_(BOOLEAN *ss) { log_[0] = 0; return port->Connect(port, ss); }
static EXTRAS_USB_DEVICE_PORT_STATE state(BOOLEAN a, FUSB302_ORIENTATION o)
{
    EXTRAS_USB_DEVICE_PORT_STATE s = { 0 };
    attached = a;
    side = o;
    CHECK(port->GetState(port, &s) == EFI_SUCCESS, "state");
    return s;
}
static void offer(void) { port = NULL; plat = NULL; UsbDevicePortInstall(); }

int main(void)
{
    EXTRAS_USB_DEVICE_PORT_STATE s;
    BOOLEAN ss;
    char serial[17];

    /* Who is offered what. */
    PcdUsbDiskModeValue = FALSE; offer();
    CHECK(!port && !plat, "an image without the mode offers a port");
    PcdUsbDiskModeValue = TRUE; has_port = 0; offer();
    CHECK(!port && !plat, "a board without the port offers it");
    has_port = 1; PcdUsbDiskBoardIdValue = 0; offer();
    CHECK(port && !plat, "no board ID: the menu, and nothing for an installer");
    PcdUsbDiskBoardIdValue = 0x35880001; offer();
    CHECK(port && plat, "the TaishanPi 4M");
    if (!port || !plat) return 1;
    CHECK(port->Dwc3Base == 0xFC000000 && port->SuperSpeedLanes && port->Connector == ExtrasUsbConnectorTypeC, "DRD0, USB 3, USB-C");
    CHECK(strlen(port->Serial) == 16 && strspn(port->Serial, "0123456789ABCDEF") == 16, "serial \"%s\"", port->Serial);
    strcpy(serial, port->Serial); offer();
    CHECK(strcmp(serial, port->Serial) == 0, "the serial number changes");
    CHECK(plat->BoardId == 0x35880001 && !strcmp(plat->BoardName, "TaishanPi 4M"), "board");
    CHECK(plat->RegionCount == 2 &&
          plat->Regions[0].First == 34 * 512 && plat->Regions[0].End == 0x7FF * 512 &&
          plat->Regions[1].First == 0x800 * 512 && plat->Regions[1].End == 0x4800 * 512, "protected regions");

    /* Entering. */
    drd0 = 0;
    CHECK(EFI_ERROR(enter()), "without the controller");
    LOG_IS("");
    drd0 = 1; dp_runs = 1;
    CHECK(enter() == EFI_ACCESS_DENIED, "a monitor on the port");
    LOG_IS("dp-release ");
    dp_runs = 0; host_keeps = 1;
    CHECK(EFI_ERROR(enter()), "the host driver stays");
    LOG_IS("dp-release host-stop ");
    host_keeps = 0;
    CHECK(enter() == EFI_SUCCESS, "enter");
    LOG_IS("dp-release host-stop not-valid pins 5V-off Rd ");
    chip_fails = 1;
    CHECK(enter() == EFI_SUCCESS, "Rd is the chip's power-on state, go on");
    chip_fails = 0;

    /* The plug. */
    s = state(FALSE, Fusb302OrientationUnknown);
    CHECK(!s.Attached && s.Orientation == 0, "nothing there");
    s = state(TRUE, Fusb302OrientationReverse);
    CHECK(s.Attached && s.Orientation == Fusb302OrientationReverse, "turned round");
    s = state(TRUE, Fusb302OrientationUnknown);
    CHECK(s.Attached && s.Orientation == Fusb302OrientationReverse, "a message on CC turned the plug");
    s = state(FALSE, Fusb302OrientationUnknown);
    s = state(TRUE, Fusb302OrientationUnknown);
    CHECK(s.Attached && s.Orientation == 0, "the side of a plug that was out");
    i2c_fails = 1;
    CHECK(EFI_ERROR(port->GetState(port, &s)), "I2C failure");
    i2c_fails = 0;

    /* Connecting, both ways round. */
    state(TRUE, Fusb302OrientationNormal); ss = TRUE;
    CHECK(connect_(&ss) == EFI_SUCCESS && ss, "USB 3");
    LOG_IS("phy-on core valid ");
    CHECK(map.Usb && map.DpLanes == 2 && map.UsbRxPad == 0 && !map.LaneMuxDp[0] && !map.LaneMuxDp[1], "normal: USB on pads 0 and 1");
    state(TRUE, Fusb302OrientationReverse); ss = TRUE;
    CHECK(connect_(&ss) == EFI_SUCCESS && ss, "USB 3, turned round");
    CHECK(map.Usb && map.UsbRxPad == 2 && !map.LaneMuxDp[2] && !map.LaneMuxDp[3], "turned round: USB on pads 2 and 3");
    phy_fails = 1; ss = TRUE;
    CHECK(connect_(&ss) == EFI_SUCCESS && !ss, "a PHY that does not start leaves USB 2");
    LOG_IS("phy-on phy-off core valid ");
    phy_fails = 0; ss = FALSE;
    CHECK(connect_(&ss) == EFI_SUCCESS && !ss, "USB 2 wanted");
    LOG_IS("phy-off core valid ");
    core_fails = 1; ss = TRUE;
    CHECK(EFI_ERROR(connect_(&ss)), "the controller's reset failed");
    LOG_IS("phy-on core ");
    core_fails = 0;

    log_[0] = 0;
    port->Disconnect(port);
    LOG_IS("not-valid phy-off ");

    printf("usb-device-port: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
