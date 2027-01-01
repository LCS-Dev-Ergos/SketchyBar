#include "providers/volume.h"
#include "events/event.h"

extern bool g_volume_events;

#if __MAC_OS_X_VERSION_MAX_ALLOWED < 120000
#define kAudioObjectPropertyElementMain kAudioObjectPropertyElementMaster
#endif

static AudioObjectPropertyAddress kHardwareDevicePropertyAddress = {
                                   kAudioHardwarePropertyDefaultOutputDevice,
                                   kAudioObjectPropertyScopeGlobal,
                                   kAudioObjectPropertyElementMain           };

static AudioObjectPropertyAddress kVolumeMainPropertyAddress = {
                                            kAudioDevicePropertyVolumeScalar,
                                            kAudioObjectPropertyScopeOutput,
                                            kAudioObjectPropertyElementMain  };

static AudioObjectPropertyAddress kVolumeLeftPropertyAddress = {
                                            kAudioDevicePropertyVolumeScalar,
                                            kAudioObjectPropertyScopeOutput,
                                            1                                };

static AudioObjectPropertyAddress kMuteMainPropertyAddress = {
                                            kAudioDevicePropertyMute,
                                            kAudioObjectPropertyScopeOutput,
                                            kAudioObjectPropertyElementMain  };

static AudioObjectPropertyAddress kMuteLeftPropertyAddress = {
                                            kAudioDevicePropertyMute,
                                            kAudioObjectPropertyScopeOutput,
                                            1                                };

static const AudioObjectPropertyAddress* kDeviceAddresses[] = {
                                            &kMuteMainPropertyAddress,
                                            &kMuteLeftPropertyAddress,
                                            &kVolumeMainPropertyAddress,
                                            &kVolumeLeftPropertyAddress      };

#define DEVICE_ADDRESS_COUNT (sizeof(kDeviceAddresses) / sizeof(kDeviceAddresses[0]))

// CoreAudio calls the listeners on its own thread. They hand over to the main
// thread, which owns the state below, without waiting for it: the main thread
// may itself be waiting for CoreAudio.
static float g_last_volume = -1.f;
static AudioObjectID g_audio_id = 0;

static uint32_t device_get_mute(AudioObjectID id, const AudioObjectPropertyAddress* address) {
  uint32_t muted = 0;
  uint32_t size = sizeof(uint32_t);
  AudioObjectGetPropertyData(id, address, 0, NULL, &size, &muted);
  return muted;
}

static float device_get_scalar(AudioObjectID id, const AudioObjectPropertyAddress* address) {
  float volume = 0.f;
  uint32_t size = sizeof(float);
  AudioObjectGetPropertyData(id, address, 0, NULL, &size, &volume);
  return volume;
}

static float device_get_volume(AudioObjectID id) {
  uint32_t muted_main = device_get_mute(id, &kMuteMainPropertyAddress);
  uint32_t muted_left = device_get_mute(id, &kMuteLeftPropertyAddress);
  float volume_main = device_get_scalar(id, &kVolumeMainPropertyAddress);
  float volume_left = device_get_scalar(id, &kVolumeLeftPropertyAddress);

  if (volume_left > 0.f) return (muted_left || muted_main) ? 0.f : volume_left;
  return muted_main ? 0.f : volume_main;
}

static void volume_update(float volume) {
  if (volume > g_last_volume + 1e-2 || volume < g_last_volume - 1e-2) {
    g_last_volume = volume;
    struct event event = { (void*) &volume, VOLUME_CHANGED };
    event_post(&event);
  }
}

static OSStatus handler(AudioObjectID id, uint32_t address_count, const AudioObjectPropertyAddress* addresses, void* context) {
  float volume = device_get_volume(id);
  dispatch_async(dispatch_get_main_queue(), ^{
    if (id == g_audio_id) volume_update(volume);
  });
  return KERN_SUCCESS;
}

static AudioObjectID default_output_device(void) {
  AudioObjectID id = 0;
  uint32_t size = sizeof(AudioObjectID);
  AudioObjectGetPropertyData(kAudioObjectSystemObject,
                             &kHardwareDevicePropertyAddress,
                             0,
                             NULL,
                             &size,
                             &id                             );
  return id;
}

static void volume_select_device(AudioObjectID id) {
  for (uint32_t i = 0; g_audio_id && i < DEVICE_ADDRESS_COUNT; i++) {
    AudioObjectRemovePropertyListener(g_audio_id,
                                      kDeviceAddresses[i],
                                      &handler,
                                      NULL                );
  }

  g_audio_id = id;
  for (uint32_t i = 0; i < DEVICE_ADDRESS_COUNT; i++) {
    AudioObjectAddPropertyListener(id, kDeviceAddresses[i], &handler, NULL);
  }
}

static OSStatus device_changed(AudioObjectID id, uint32_t address_count, const AudioObjectPropertyAddress* addresses, void* context) {
  dispatch_async(dispatch_get_main_queue(), ^{
    volume_select_device(default_output_device());
    forced_volume_event();
  });
  return KERN_SUCCESS;
}

void forced_volume_event(void) {
  g_last_volume = -1.f;
  volume_update(device_get_volume(g_audio_id));
}

void begin_receiving_volume_events(void) {
  if (g_volume_events) return;
  g_volume_events = true;

  volume_select_device(default_output_device());
  AudioObjectAddPropertyListener(kAudioObjectSystemObject,
                                 &kHardwareDevicePropertyAddress,
                                 &device_changed,
                                 NULL                            );
}
