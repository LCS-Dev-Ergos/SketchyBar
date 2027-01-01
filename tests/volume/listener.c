// Calls the CoreAudio listeners of src/providers/volume.c on a foreign thread while the
// main thread waits for them, as it does inside a CoreAudio call. They waited
// for the main thread before, which hangs here until CTest stops the test.
// CoreAudio is stubbed.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>

#include "../../src/providers/volume.c"

bool g_volume_events;

static AudioObjectID g_device = 10;
static float g_volume = 0.5f;
static AudioObjectPropertyListenerProc g_volume_listener;
static AudioObjectPropertyListenerProc g_device_listener;
static const AudioObjectPropertyAddress g_no_addresses[1];
static int g_listeners;
static int g_events;
static float g_seen;

OSStatus AudioObjectGetPropertyData(AudioObjectID id, const AudioObjectPropertyAddress* address, UInt32 qualifier_size, const void* qualifier, UInt32* size, void* data) {
  if (address->mSelector == kAudioHardwarePropertyDefaultOutputDevice)
    *(AudioObjectID*)data = g_device;
  else if (address->mSelector == kAudioDevicePropertyVolumeScalar)
    *(float*)data = g_volume;
  return noErr;
}

OSStatus AudioObjectAddPropertyListener(AudioObjectID id, const AudioObjectPropertyAddress* address, AudioObjectPropertyListenerProc listener, void* data) {
  if (id == kAudioObjectSystemObject) {
    g_device_listener = listener;
  } else {
    g_volume_listener = listener;
    g_listeners++;
  }
  return noErr;
}

OSStatus AudioObjectRemovePropertyListener(AudioObjectID id, const AudioObjectPropertyAddress* address, AudioObjectPropertyListenerProc listener, void* data) {
  assert(pthread_main_np());
  g_listeners--;
  return noErr;
}

void event_post(struct event* event) {
  // As in src/events/event.c, a foreign thread waits for the main thread.
  if (!pthread_main_np()) {
    dispatch_sync(dispatch_get_main_queue(), ^{ event_post(event); });
    return;
  }
  assert(event->type == VOLUME_CHANGED);
  g_events++;
  g_seen = *(float*)event->context;
}

static void* call_volume_listener(void* id) {
  g_volume_listener((AudioObjectID)(uintptr_t)id, 0, g_no_addresses, NULL);
  return NULL;
}

static void* call_device_listener(void* id) {
  g_device_listener(kAudioObjectSystemObject, 0, g_no_addresses, NULL);
  return NULL;
}

static void call(void* (*function)(void*), uintptr_t id) {
  pthread_t thread;
  assert(pthread_create(&thread, NULL, function, (void*)id) == 0);
  assert(pthread_join(thread, NULL) == 0);
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
}

int main(void) {
  begin_receiving_volume_events();
  assert(g_listeners == 4);

  call(call_volume_listener, 10);
  assert(g_events == 1 && g_seen == 0.5f);

  // An unchanged volume posts nothing, and neither does another device.
  call(call_volume_listener, 10);
  g_volume = 0.7f;
  call(call_volume_listener, 11);
  assert(g_events == 1);

  // A new device takes over the listeners and reports its volume.
  g_device = 20;
  call(call_device_listener, 0);
  assert(g_listeners == 4);
  assert(g_events == 2 && g_seen == 0.7f);

  printf("volume listeners: passed\n");
  return 0;
}
