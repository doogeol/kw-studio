# The host simulation. One option: the host compiler's atomics work across threads.
# 호스트 시뮬레이션이다. 호스트 컴파일러의 원자적 연산이 스레드 간에 동작한다는 옵션이 하나 있다.
set(KW_SOC_CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
