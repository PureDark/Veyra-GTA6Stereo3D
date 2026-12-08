"""Build console color shaders using the original shader bodies supplied by the user."""
import hashlib
import subprocess
from pathlib import Path


def raw(data):
    return ".byte " + ",".join(hex(value) for value in data) + "\n"


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def generate(inputs: Path, out: Path, tools: Path):
    scene='''
    v_cvt_u32_f32 v0, v2
    v_cvt_u32_f32 v1, v3
    v_min_u32 v0, 1919, v0
    v_min_u32 v1, 1079, v1
    s_load_dwordx8 s[4:11], s[2:3], 0
    s_waitcnt lgkmcnt(0)
    image_load v[4:7], v[0:1], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
    s_waitcnt vmcnt(0)
    '''
    export='''
    v_cvt_pkrtz_f16_f32 v0, v4, v5
    v_cvt_pkrtz_f16_f32 v1, v6, v7
    exp mrt0 v0, v0, v1, v1 done compr vm
    s_endpgm
    '''
    dither='''
    s_load_dwordx2 s[12:13], s[2:3], 0x20
    s_load_dwordx8 s[24:31], s[0:1], 0x200
    s_waitcnt lgkmcnt(0)
    s_load_dwordx4 s[16:19], s[12:13], 0xbc
    v_and_b32 v8, 63, v0
    v_and_b32 v9, 63, v1
    s_waitcnt lgkmcnt(0)
    v_mov_b32 v10, s16
    v_and_b32 v10, 31, v10
    image_load v8, v[8:10], s[24:31] dmask:0x1 dim:SQ_RSRC_IMG_2D_ARRAY
    s_waitcnt vmcnt(0)
    v_mad_f32 v8, 2.0, v8, -1.0
    v_mad_f32 v4, s17, v8, v4
    v_mad_f32 v5, s18, v8, v5
    v_mad_f32 v6, s19, v8, v6
    '''
    def original(filename, length, expected):
        data = (inputs / filename).read_bytes()[:length]
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f"Unexpected shader prefix in {filename}")
        return data

    # Prefix hashes describe executable bytes, not toolchain metadata after s_endpgm.
    hdr=original("shader-1059c4d200.bin", 0x638, "acfd4253d0c92e701144b79942941d3f65b8856d680b71d2fa8b2561ab048fa7")
    ui=original("shader-1059c4e000.bin", 0x400, "049488268df720d231bc70149f39ac87d65c2c007d545283ba11d1d93dddd8d4")
    sdr=original("shader-1059c5a600.bin", 0x90, "bb4c276014f2cf71b8af4079a96238a07dfca0c70913fc51ebfe3f8c5bfea65c")
    assert hdr[0x54:0x5c]==bytes.fromhex('080f9cf004048100')
    assert ui[0x28:0x30]==bytes.fromhex('010011c8010115c8')
    assert sdr[0x3c:0x44]==bytes.fromhex('010409c801050dc8')
    variants=[
     ('scene_hdr',original("shader-106cc24a00.bin", 0x234, "9dfed7ad05d560927d9e0b4d9e2dda66ce846d92021ec911a09f3d1fa6b45072"),scene+export,0x330,0,0xe,1920,1080),
     ('scene_sdr',original("shader-106c684c00.bin", 0x288, "1c4ce04d3e8759e650478c676a01cc63a536978f322b3ced6491a32c583f1fb9"),scene+dither+export,0,0,0xe,1920,1080),
     ('ui_hdr',ui,raw(ui[:0x30])+'v_add_f32 v4, v4, v4\nv_add_f32 v5, v5, v5\n'+raw(ui[0x30:]),0x550,0x20,0xc,3840,2160),
     ('ui_sdr',sdr,raw(sdr[:0x44])+'v_add_f32 v2, v2, v2\nv_add_f32 v3, v3, v3\n'+raw(sdr[0x44:]),0,0x10,0xc,3840,2160),
     ('output_hdr',hdr,raw(hdr[:0x54])+'''v_cvt_u32_f32 v4, v2
    v_cvt_u32_f32 v5, v3
    image_load v[4:7], v[4:5], s[4:11] dmask:0xf dim:SQ_RSRC_IMG_2D
    '''+raw(hdr[0x5c:]),0x770,0x30,0xc,3840,2160)]
    header = "#pragma once\n"
    entries = []
    blob = bytearray()
    for index,(name,original,asm,tablebytes,offset,reg,w,h) in enumerate(variants):
        tag = [0x14d856b0,0xee950afa,0x06ec473a,0xc656f06d,0x63515403][index]
        source = out / ("final-" + name + ".s")
        obj = source.with_suffix(".o")
        binary = source.with_suffix(".bin")
        source.write_text(".text\n.globl shader\nshader:\n" + asm)
        subprocess.run([tools / "clang", "-x", "assembler", "--target=amdgcn-amd-amdhsa",
                        "-mcpu=gfx1013", "-mwavefrontsize64", "-c", source, "-o", obj], check=True)
        subprocess.run([tools / "llvm-objcopy", "-O", "binary", "-j", ".text", obj, binary], check=True)
        data = binary.read_bytes()
        assert len(data) < 0xf00
        start = len(blob)
        blob.extend(data)
        entries.append(f"{{{start},{len(data)},{len(original)},0x{fnv(original):08x}u,"
                       f"0x{tag:08x}u,{tablebytes},{offset},{reg},{w},{h}}}")
    header += "static const unsigned char shader_code[]={" + ",".join(map(str, blob)) + "};\n"
    header += "static const struct g6f_shader shaders[]={" + ",".join(entries) + "};\n"
    (out / "final_color_shaders.h").write_text(header)
