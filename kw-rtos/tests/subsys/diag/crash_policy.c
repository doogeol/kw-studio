/* The policy of test_recovery.c, which changes it: a definition beside the header, where the table is constant.
 * test_recovery.c에서 변경하는 정책이다. 헤더에서는 표가 상수이므로 정의는 헤더 밖에 둔다. */
#include <stdint.h>
struct kw_recovery_rule { uint8_t cause; uint8_t action; };
extern struct kw_recovery_rule kw_recovery_rules[3];
struct kw_recovery_rule kw_recovery_rules[3] = { { 0, 0 } };
extern struct kw_recovery_rule *const policy;
struct kw_recovery_rule *const policy = kw_recovery_rules;
