#include <stdbool.h>

#define HOTLOAD_STATE_ENABLED true
#define HOTLOAD_STATE_DISABLED false

void exec_config_file(void);
void hotload_request(void);
void hotload_config_registered(void);
int begin_receiving_config_change_events(void);
void hotload_set_state(int state);
int hotload_get_state(void);
bool set_config_file_path(char* file);
