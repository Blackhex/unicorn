import gc
import weakref

import pytest

from unicorn import (
    UC_ARCH_ARM64,
    UC_ERR_HOOK,
    UC_HOOK_CODE,
    UC_MODE_ARM,
    Uc,
    UcError,
)


ADDRESS = 0x10000
ARM64_NOP = b"\x1f\x20\x03\xd5"
CODE = ARM64_NOP * 2


def make_uc():
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    uc.mem_map(ADDRESS, 0x1000)
    uc.mem_write(ADDRESS, CODE)

    return uc


def test_hook_suspend_resume_matches_native_callback_state():
    uc = make_uc()
    suspended_calls = []
    active_calls = []

    def suspended_callback(_uc, address, _size, _user_data):
        suspended_calls.append(address)

    callback_ref = weakref.ref(suspended_callback)
    suspended_handle = uc.hook_add(UC_HOOK_CODE, suspended_callback)
    uc.hook_add(
        UC_HOOK_CODE,
        lambda _uc, address, _size, _user_data: active_calls.append(address),
    )

    del suspended_callback
    gc.collect()

    uc.hook_suspend(suspended_handle)
    uc.hook_suspend(suspended_handle)
    assert uc.hook_is_suspended(suspended_handle) is True
    assert callback_ref() is not None

    uc.emu_start(ADDRESS, ADDRESS + len(CODE))
    assert suspended_calls == []
    assert active_calls == [ADDRESS, ADDRESS + len(ARM64_NOP)]

    uc.hook_resume(suspended_handle)
    uc.hook_resume(suspended_handle)
    assert uc.hook_is_suspended(suspended_handle) is False

    uc.emu_start(ADDRESS, ADDRESS + len(CODE))
    assert suspended_calls == [ADDRESS, ADDRESS + len(ARM64_NOP)]
    assert active_calls == [
        ADDRESS,
        ADDRESS + len(ARM64_NOP),
        ADDRESS,
        ADDRESS + len(ARM64_NOP),
    ]

    uc.hook_del(suspended_handle)
    gc.collect()
    assert callback_ref() is None


def test_hook_suspend_maps_invalid_and_foreign_handles():
    uc = make_uc()
    foreign_uc = make_uc()
    foreign_handle = foreign_uc.hook_add(
        UC_HOOK_CODE,
        lambda *_args: None,
    )

    for handle in (0, foreign_handle):
        for operation in (
            uc.hook_suspend,
            uc.hook_resume,
            uc.hook_is_suspended,
        ):
            with pytest.raises(UcError) as exc_info:
                operation(handle)

            assert exc_info.value.errno == UC_ERR_HOOK


def test_hook_suspend_survives_multiple_emu_start_calls():
    uc = make_uc()
    suspended_calls = []
    active_calls = []

    suspended_handle = uc.hook_add(
        UC_HOOK_CODE,
        lambda _uc, address, _size, _user_data: suspended_calls.append(address),
    )
    uc.hook_add(
        UC_HOOK_CODE,
        lambda _uc, address, _size, _user_data: active_calls.append(address),
    )
    uc.hook_suspend(suspended_handle)

    for _ in range(3):
        uc.emu_start(ADDRESS, ADDRESS + len(CODE))

    assert suspended_calls == []
    assert active_calls == [ADDRESS, ADDRESS + len(ARM64_NOP)] * 3

    uc.hook_resume(suspended_handle)
    uc.emu_start(ADDRESS, ADDRESS + len(CODE))

    assert suspended_calls == [ADDRESS, ADDRESS + len(ARM64_NOP)]
    assert active_calls == [ADDRESS, ADDRESS + len(ARM64_NOP)] * 4
