/**
 * @file
 * \~english @brief Device identities fixed by the board. Check the address before reading api or cfg.
 * \~korean  @brief 보드가 정한 장치 주소부터 확인한 뒤 api와 cfg를 읽는다.
 */
#ifndef KW_CLASS_H
#define KW_CLASS_H
#include <devicetree_generated.h>

#define KW_CLASS_ID(name, id) KW_CLASS_##id,
enum kw_class { KW_CLASS_NONE, KW_DT_CLASSES(KW_CLASS_ID) };
#undef KW_CLASS_ID

/* Expand the short list here. A known class removes all unrelated devices and a fixed role folds
 * to a constant. There is no second table or writable registration state.
 * 상수 클래스와 역할은 컴파일 시 결정된다. 별도 포인터 표나 등록용 RAM이 필요 없다. */
KW_INLINE int kw_dev_is(const struct kw_device *dev, enum kw_class cls)
{
#define KW_MATCH(n, id, object) if (cls == KW_CLASS_##id && dev == &object) return 1;
    KW_DT_DEVICES(KW_MATCH)
#undef KW_MATCH
    return 0;
}

KW_INLINE const struct kw_device *kw_dev_resolve_slot(uint8_t slot, enum kw_class cls)
{
#define KW_RESOLVE(n, id, object) if (cls == KW_CLASS_##id && slot == n) return &object;
    KW_DT_DEVICES(KW_RESOLVE)
#undef KW_RESOLVE
    return 0;
}
#endif
