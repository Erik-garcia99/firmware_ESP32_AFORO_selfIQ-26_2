"""Run real driver adjustment/NVS functions on the host with hardware stubs."""
from pathlib import Path
import subprocess
import tempfile
import unittest

MAIN = Path(__file__).resolve().parents[1]


def function(source, name):
    # Find declaration start without assuming a fixed return type width.
    start = source.rfind('\n', 0, source.index(name)) + 1
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


class DriverAdjustmentTests(unittest.TestCase):
    def test_commit_reboot_duplicates_expiration_and_failure(self):
        source = (MAIN / 'modules/HLK-LD2450/ld2450.c').read_text()
        saved = source[source.index('static struct {'):source.index('typedef struct {\n    aforo_adjustment_t')]
        code = r'''
#include <assert.h>
#include <stdio.h>
#include "modules/HLK-LD2450/aforo_control.h"
typedef int esp_err_t;
typedef int nvs_handle_t;
#define ESP_OK 0
#define NVS_READONLY 0
#define NVS_READWRITE 1
#define pdTRUE 1
#define portTICK_PERIOD_MS 1
#define ESP_LOGI(...) ((void)0)
#define LD2450_UART_PORT 1
static int s_entries, s_exits, s_occupancy;
static int s_adjustments;
static uint64_t s_last_adjustment_deadline;
static const char *TAG;
static bool s_tracks[4];
static size_t s_buf_len;
static uint64_t now_ms = 1000;
static int fail_commit, flushes;
static unsigned char durable[128], staged[128];
static size_t durable_len, staged_len;
static int nvs_open(const char *ns, int mode, int *h) {
  (void)ns; (void)mode; *h=1; staged_len=0; return 0;
}
static int nvs_get_blob(int h, const char *key, void *value, size_t *len) {
  (void)h; (void)key;
  if (!durable_len) return 1;
  assert(*len >= durable_len);
  memcpy(value, durable, durable_len); *len=durable_len; return 0;
}
static int nvs_get_i32(int h, const char *key, int32_t *value) {
  (void)h; *value = !strcmp(key,"entries") ? 17 : !strcmp(key,"exits") ? 16 : 3; return 0;
}
static int nvs_set_blob(int h, const char *key, const void *data, size_t len) {
  (void)h; (void)key; memcpy(staged,data,len); staged_len=len; return 0;
}
static int nvs_commit(int h) {
  (void)h; if (fail_commit) return 1;
  memcpy(durable,staged,staged_len); durable_len=staged_len; return 0;
}
static void nvs_close(int h) { (void)h; }
static uint64_t xTaskGetTickCount(void) { return now_ms; }
static void uart_flush_input(int port) { (void)port; flushes++; }
'''
        code += saved
        code += '''
typedef struct {
    aforo_adjustment_t command;
    void (*result)(const aforo_adjustment_t *, uint8_t);
} adjustment_work_t;
static adjustment_work_t pending;
static bool queued;
static int xQueueReceive(int queue, void *work, int wait) {
  (void)queue; (void)wait;
  if (!queued) return 0;
  memcpy(work,&pending,sizeof(pending)); queued=false; return 1;
}
'''
        for name in ('aforo_load_nvs', 'aforo_save_nvs', 'process_adjustment'):
            code += function(source, name) + '\n'
        code += r'''
static uint8_t last_status;
static void result(const aforo_adjustment_t *cmd, uint8_t status) {
  (void)cmd; last_status=status;
}
static void run(uint8_t id, uint8_t occupancy, uint64_t deadline) {
  memset(&pending,0,sizeof(pending));
  pending.command.id[0]=id; pending.command.occupancy=occupancy;
  pending.command.deadline_ms=deadline; pending.result=result;
  queued=true; process_adjustment();
}
int main(void) {
  (void)TAG;
  aforo_load_nvs(); /* migrate old scalar keys, preserving the offset */
  assert(s_entries==17 && s_exits==16 && s_occupancy==3);
  s_tracks[0]=true; s_buf_len=30;
  run(1,1,11000);
  assert(last_status==0 && s_occupancy==1);
  assert(s_entries==17 && s_exits==16 && !s_tracks[0] && !s_buf_len && flushes==1);
  s_occupancy++; /* someone enters after confirmation */
  run(1,1,11000);
  assert(last_status==0 && s_occupancy==2 && flushes==1);
  run(1,0,11000); /* ID reused with different body */
  assert(last_status==3 && s_occupancy==2);
  run(2,0,999); assert(last_status==1 && s_occupancy==2);
  run(2,0,99999); assert(last_status==1 && s_occupancy==2);
  fail_commit=1;
  run(2,0,12000); assert(last_status==4 && s_occupancy==2);
  fail_commit=0;
  s_occupancy=99; memset(&s_saved_aforo,0,sizeof(s_saved_aforo));
  s_last_adjustment_deadline=0;
  aforo_load_nvs(); /* simulated reboot restores the committed correction */
  assert(s_occupancy==1 && s_entries==17 && s_exits==16);
  run(3,0,12000); assert(last_status==0 && s_occupancy==0);
  assert(s_entries==17 && s_exits==16);
  run(1,1,11000); assert(last_status==1 && s_occupancy==0);
  char boot[17]="0123456789abcdef";
  uint8_t raw[AFORO_REQUEST_BYTES]={2,1};
  memcpy(raw+18,boot,16); raw[40]=0x27; raw[41]=0x10; raw[42]=1;
  aforo_adjustment_t command;
  assert(aforo_parse_adjustment(raw,sizeof(raw),boot,&command));
  assert(command.deadline_ms==10000 && command.occupancy==1);
  assert(!aforo_parse_adjustment(raw,sizeof(raw)-1,boot,&command));
  raw[18]='f'; assert(!aforo_parse_adjustment(raw,sizeof(raw),boot,&command));
  raw[18]='0'; raw[42]=101; assert(!aforo_parse_adjustment(raw,sizeof(raw),boot,&command));
  puts("aforo: real adjustment, migration, NVS failure, replay, reboot, boot/TTL OK");
}
'''
        with tempfile.TemporaryDirectory(dir='/tmp/opencode') as work:
            test = Path(work) / 'test.c'
            test.write_text(code)
            binary = Path(work) / 'test'
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-I', str(MAIN), str(test), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
