# By Ryan Hileman, issue #9

# this prints out 2 lines and the contents must be the same

import ctypes
import regress
from unicorn import *
from unicorn.arm64_const import UC_CPU_ARM64_A72, UC_ARM64_REG_PC, UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X11, UC_ARM64_REG_W0
from unicorn.x86_const import UC_X86_REG_RCX, UC_X86_REG_RAX, UC_X86_REG_RIP, UC_X86_REG_RDX


class MemMap(regress.RegressTest):

    def test_mmap_write(self):
        uc = Uc(UC_ARCH_X86, UC_MODE_64)

        uc.mem_map(0x8048000, 0x2000)
        uc.mem_write(0x8048000, b'test')
        s1 = uc.mem_read(0x8048000, 4)

        self.assertEqual(b'test', s1)

        uc.mem_map(0x804a000, 0x8000)
        s2 = uc.mem_read(0x8048000, 4)

        self.assertEqual(s1, s2)

    def test_mmap_invalid(self):
        u = Uc(UC_ARCH_X86, UC_MODE_32)

        with self.assertRaises(UcError):
            u.mem_map(0x2000, 0)

        with self.assertRaises(UcError):
            u.mem_map(0x4000, 1)

    def test_mmap_weird(self):
        u = Uc(UC_ARCH_X86, UC_MODE_32)

        for i in range(20):
            with self.assertRaises(UcError):
                u.mem_map(i * 0x1000, 5)
                u.mem_read(i * 0x1000 + 6, 1)

    def test_mixed_engine_handoffs(self):
        backing = ctypes.create_string_buffer(0x1000)
        arm_engine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        x64_engine = Uc(UC_ARCH_X86, UC_MODE_64)
        arm_engine.ctl_set_cpu_model(UC_CPU_ARM64_A72)
        engines = {'arm64ec': arm_engine, 'x64': x64_engine}
        for engine in engines.values():
            engine.mem_map_ptr(0x1000, 0x1000, UC_PROT_ALL, ctypes.addressof(backing))
        arm_engine.mem_write(0x1000, bytes.fromhex('010000b960011fd6'))
        arm_engine.mem_write(0x1020, bytes.fromhex('ff01ffe0'))
        arm_engine.mem_write(0x1040, bytes.fromhex('020040b9'))
        arm_engine.reg_write(UC_ARM64_REG_X0, 0x1800)
        arm_engine.reg_write(UC_ARM64_REG_X1, 0x11223344)
        arm_engine.reg_write(UC_ARM64_REG_X11, 0x1020)
        x64_engine.reg_write(UC_X86_REG_RCX, 0x1800)
        x64_engine.reg_write(UC_X86_REG_RAX, 0x1040)
        ranges = ((0x1000, 0x1008, 'arm64ec'),
                  (0x1020, 0x1024, 'x64'),
                  (0x1040, 0x1044, 'arm64ec'))
        visits = []
        address = 0x1000
        try:
            for step in range(5):
                selected = next(item for item in ranges if item[0] <= address < item[1])
                _, end, isa = selected
                engine = engines[isa]
                visits.append((isa, address))
                engine.emu_start(address, end, count=1)
                pc_register = UC_ARM64_REG_PC if isa == 'arm64ec' else UC_X86_REG_RIP
                address = engine.reg_read(pc_register)
            self.assertEqual(address, 0x1044)
            self.assertEqual(arm_engine.reg_read(UC_ARM64_REG_X2), 0x11223345)
            self.assertEqual(visits, [('arm64ec', 0x1000), ('arm64ec', 0x1004),
                                     ('x64', 0x1020), ('x64', 0x1022),
                                     ('arm64ec', 0x1040)])
        finally:
            for engine in engines.values():
                engine.mem_unmap(0x1000, 0x1000)

    def test_mixed_page_decode_boundary(self):
        backing = ctypes.create_string_buffer(0x1000)
        arm_engine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        x64_engine = Uc(UC_ARCH_X86, UC_MODE_64)
        arm_engine.ctl_set_cpu_model(UC_CPU_ARM64_A72)
        for engine in (arm_engine, x64_engine):
            engine.mem_map_ptr(0x1000, 0x1000, UC_PROT_ALL, ctypes.addressof(backing))
        arm_engine.mem_write(0x1000, bytes.fromhex('e00080520f1f00cc'))
        try:
            arm_engine.emu_start(0x1000, 0x1004, count=1)
            self.assertEqual(arm_engine.reg_read(UC_ARM64_REG_PC), 0x1004)
            self.assertEqual(arm_engine.reg_read(UC_ARM64_REG_W0), 7)
            x64_engine.emu_start(0x1004, 0x1007, count=1)
            self.assertEqual(x64_engine.reg_read(UC_X86_REG_RIP), 0x1007)
            with self.assertRaises(UcError) as failure:
                arm_engine.emu_start(0x1004, 0x1008, count=1)
            # Exact oracle: A72 backend signals invalid cross-ISA code (x64 NOP/int3 bytes) 
            # as UC_ERR_EXCEPTION (reserved instruction). Capstone-verified bytes at 0x1004.
            self.assertEqual(failure.exception.errno, UC_ERR_EXCEPTION)
        finally:
            for engine in (arm_engine, x64_engine):
                engine.mem_unmap(0x1000, 0x1000)

    def test_mixed_engine_callback_error(self):
        for raises in (True, False):
            with self.subTest(raises=raises):
                backing = ctypes.create_string_buffer(0x1000)
                arm_engine = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
                x64_engine = Uc(UC_ARCH_X86, UC_MODE_64)
                arm_engine.ctl_set_cpu_model(UC_CPU_ARM64_A72)
                for engine in (arm_engine, x64_engine):
                    engine.mem_map_ptr(0x1000, 0x1000, UC_PROT_ALL, ctypes.addressof(backing))
                x64_engine.mem_write(0x1020, bytes.fromhex('ff01'))
                arm_engine.mem_write(0x1040, bytes.fromhex('020040b9'))
                x64_engine.reg_write(UC_X86_REG_RCX, 0x1800)
                arm_engine.reg_write(UC_ARM64_REG_X0, 0x1800)
                arm_engine.reg_write(UC_ARM64_REG_X2, 0x99887766)
                visits = []

                def on_code(engine, address, size, data):
                    visits.append(('x64', address))
                    if raises:
                        raise ValueError('handoff callback')
                    engine.emu_stop()

                handle = x64_engine.hook_add(UC_HOOK_CODE, on_code)
                try:
                    if raises:
                        with self.assertRaisesRegex(ValueError, 'handoff callback'):
                            x64_engine.emu_start(0x1020, 0x1022, count=1)
                    else:
                        x64_engine.emu_start(0x1020, 0x1022, count=1)
                    self.assertEqual(visits, [('x64', 0x1020)])
                    self.assertEqual(x64_engine.reg_read(UC_X86_REG_RIP), 0x1020)
                    self.assertEqual(arm_engine.reg_read(UC_ARM64_REG_X2), 0x99887766)
                    self.assertEqual(bytes(arm_engine.mem_read(0x1800, 4)), b'\0' * 4)
                finally:
                    x64_engine.hook_del(handle)
                    for engine in (arm_engine, x64_engine):
                        engine.mem_unmap(0x1000, 0x1000)


if __name__ == '__main__':
    regress.main()
