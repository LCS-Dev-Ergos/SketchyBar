#include <CoreWLAN/CoreWLAN.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include "providers/wifi.h"
#include "events/event.h"

static void update_ssid(SCDynamicStoreRef store, CFArrayRef keys, void* info) {
  @autoreleasepool {
    NSData* data = [[[CWWiFiClient sharedWiFiClient] interface] ssidData];
    char ssid[[data length] + 1];
    if (data) memcpy(ssid, [data bytes], [data length]);
    ssid[[data length]] = '\0'; 

    struct event event = { (void*) ssid, WIFI_CHANGED };
    event_post(&event);
  }
}

void forced_network_event(void) {
  update_ssid(NULL, NULL, NULL);
}

void begin_receiving_network_events(void) {
  SCDynamicStoreContext context = { 0, NULL, NULL, NULL, NULL };
  SCDynamicStoreRef store = SCDynamicStoreCreate(NULL, CFSTR("network"),
                                                       update_ssid,
                                                       &context         );

  const void* values[] = { CFSTR(".*/Network/Global/IPv4") };
  CFArrayRef keys = CFArrayCreate(NULL, values, 1, &kCFTypeArrayCallBacks);
  SCDynamicStoreSetNotificationKeys(store, NULL, keys);
  CFRunLoopSourceRef loop_source = SCDynamicStoreCreateRunLoopSource(NULL,
                                                                     store,
                                                                     0     );

  CFRunLoopAddSource(CFRunLoopGetCurrent(),
                     loop_source,
                     kCFRunLoopDefaultMode );
  CFRelease(keys);
}
