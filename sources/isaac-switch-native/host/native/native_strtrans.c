/* native_strtrans.c -- StringTable::GetString translation hook.
 *
 * The hook runs at the return of sub_00a272d0 (StringTable::GetString).
 * ECX=this, EBP+8=category, EBP+0xc=language, EBP+0x10=key, EBP+0x14=&error.
 * Returns localized string pointer in EAX.
 *
 * If the key has a Chinese translation, replace EAX with a guest-allocated
 * copy of the Chinese string.  The translation table covers the mod's
 * config.ini [Trans] section plus common game strings.
 */
#include "isaac_host.h"
#include <string.h>
#include <stdint.h>

static const struct { const char *key, *cn; } g_cn_trans[] = {
  { "_black_heart", " \xe9\xbb\x91\xe5\xbf\x83" },
  { "_bomb", " \xe7\x82\xb8\xe5\xbc\xb9" },
  { "_coin", " \xe9\x87\x91\xe5\xb8\x81" },
  { "_key", " \xe9\x92\xa5\xe5\x8c\x99" },
  { "_red_heart", " \xe7\xba\xa2\xe5\xbf\x83" },
  { "_soul_heart", " \xe9\xad\x82\xe5\xbf\x83" },
  { "black_hearts", "\xe9\xbb\x91\xe5\xbf\x83" },
  { "bombs", "\xe7\x82\xb8\xe5\xbc\xb9" },
  { "coins", "\xe9\x87\x91\xe5\xb8\x81" },
  { "damage", "\xe4\xbc\xa4\xe5\xae\xb3" },
  { "damage_down", "\xe4\xbc\xa4\xe5\xae\xb3\xe9\x99\x8d\xe4\xbd\x8e" },
  { "damage_up", "\xe4\xbc\xa4\xe5\xae\xb3\xe6\x8f\x90\xe5\x8d\x87" },
  { "empty_red_health", "\xe7\xa9\xba\xe5\xae\xb9\xe5\x99\xa8" },
  { "fire_rate", "\xe5\xb0\x84\xe9\x80\x9f" },
  { "heal_all_red_heart", "\xe6\xb2\xbb\xe6\x84\x88\xe6\x89\x80\xe6\x9c\x89\xe7\xba\xa2\xe5\xbf\x83" },
  { "heals", "\xe6\xb2\xbb\xe6\x84\x88 " },
  { "health", "\xe7\xba\xa2\xe5\xbf\x83" },
  { "heart_containers", "\xe7\xba\xa2\xe5\xbf\x83\xe5\xae\xb9\xe5\x99\xa8" },
  { "hearts", "\xe7\xba\xa2\xe5\xbf\x83" },
  { "keys", "\xe9\x92\xa5\xe5\x8c\x99" },
  { "luck", "\xe5\xb9\xb8\xe8\xbf\x90" },
  { "luck_down", "\xe5\xb9\xb8\xe8\xbf\x90\xe9\x99\x8d\xe4\xbd\x8e" },
  { "luck_up", "\xe5\xb9\xb8\xe8\xbf\x90\xe6\x8f\x90\xe5\x8d\x87" },
  { "range", "\xe5\xb0\x84\xe7\xa8\x8b" },
  { "range_down", "\xe5\xb0\x84\xe7\xa8\x8b\xe9\x99\x8d\xe4\xbd\x8e" },
  { "range_up", "\xe5\xb0\x84\xe7\xa8\x8b\xe6\x8f\x90\xe5\x8d\x87" },
  { "red_hearts", "\xe7\xba\xa2\xe5\xbf\x83" },
  { "shot_height", "\xe5\xb0\x84\xe7\xa8\x8b" },
  { "shot_speed", "\xe5\xbc\xb9\xe9\x80\x9f" },
  { "shotspeed", "\xe5\xbc\xb9\xe9\x80\x9f" },
  { "shotspeed_down", "\xe5\xbc\xb9\xe9\x80\x9f\xe9\x99\x8d\xe4\xbd\x8e" },
  { "shotspeed_up", "\xe5\xbc\xb9\xe9\x80\x9f\xe6\x8f\x90\xe5\x8d\x87" },
  { "soul_hearts", "\xe9\xad\x82\xe5\xbf\x83" },
  { "speed", "\xe7\xa7\xbb\xe9\x80\x9f" },
  { "speed_down", "\xe7\xa7\xbb\xe9\x80\x9f\xe9\x99\x8d\xe4\xbd\x8e" },
  { "speed_up", "\xe7\xa7\xbb\xe9\x80\x9f\xe6\x8f\x90\xe5\x8d\x87" },
  { "tears", "\xe5\xb0\x84\xe9\x80\x9f" },
  { "tears_down", "\xe5\xb0\x84\xe9\x80\x9f\xe9\x99\x8d\xe4\xbd\x8e" },
  { "tears_up", "\xe5\xb0\x84\xe9\x80\x9f\xe6\x8f\x90\xe5\x8d\x87" },
};

void isaac_hook_strtrans(uint32_t key_va, uint32_t *eax_out) {
  if (!key_va || !eax_out) return;
  const char *k = (const char *)isaac_g(key_va);
  if (!k || !*k) return;
  isaac_log("[isaac][strtrans] key='%s'", k);
  unsigned lo = 0, hi = sizeof(g_cn_trans) / sizeof(g_cn_trans[0]);
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    int c = strcmp(k, g_cn_trans[mid].key);
    if (c == 0) {
      const char *cn = g_cn_trans[mid].cn;
      size_t n = strlen(cn);
      uint32_t va = isaac_guest_alloc((uint32_t)n + 1);
      if (va) {
        memcpy(isaac_g(va), cn, n + 1);
        *eax_out = va;
      }
      return;
    }
    if (c < 0) hi = mid; else lo = mid + 1;
  }
}
