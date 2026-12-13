package org.hikolauncher.cosmetic;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.nio.charset.StandardCharsets;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import java.util.List;

/**
 * Lightweight, zero-dependency cosmetic-only JVM agent for "Vanilla + hiko Cosmetic Support" (GPL-3.0-only).
 *
 * Transforms ONLY getPackedTextures(GameProfile) and unpackTextures(Property) on:
 *   - com/mojang/authlib/services/MinecraftServicesSessionService (MC 26.x+ / authlib 10+, 13+)
 *   - com/mojang/authlib/yggdrasil/YggdrasilMinecraftSessionService (MC 1.20-1.21.x / authlib 6+, 9+)
 *
 * Strategy (zero StackMapTable math, works on Java 17/21/25):
 *   1. Clones the original method intact (preserving all bytecode, StackMapTable, exception handlers)
 *      under private name `hiko$orig$getPackedTextures` / `hiko$orig$unpackTextures`.
 *   2. Replaces the public method body with a 9-byte branchless delegate to HikoCosmeticHook.
 */
public final class HikoCosmeticAgent implements ClassFileTransformer {
    private static final String TARGET_MODERN = "com/mojang/authlib/services/MinecraftServicesSessionService";
    private static final String TARGET_LEGACY = "com/mojang/authlib/yggdrasil/YggdrasilMinecraftSessionService";

    private static final String M_PACKED_NAME = "getPackedTextures";
    private static final String M_PACKED_DESC = "(Lcom/mojang/authlib/GameProfile;)Lcom/mojang/authlib/properties/Property;";
    private static final String M_UNPACK_NAME = "unpackTextures";
    private static final String M_UNPACK_DESC = "(Lcom/mojang/authlib/properties/Property;)Lcom/mojang/authlib/minecraft/MinecraftProfileTextures;";

    public static void premain(String agentArgs, Instrumentation inst) {
        inst.addTransformer(new HikoCosmeticAgent(), false);
    }

    @Override
    public byte[] transform(ClassLoader loader,
                            String className,
                            Class<?> classBeingRedefined,
                            ProtectionDomain protectionDomain,
                            byte[] classfileBuffer) {
        if (!TARGET_MODERN.equals(className) && !TARGET_LEGACY.equals(className)) {
            return null;
        }
        try {
            return rewriteSessionService(classfileBuffer);
        } catch (Throwable t) {
            System.err.println("[hikoCosmeticAgent] Failed transforming " + className + ": " + t);
            return null;
        }
    }

    private static final class CpEntry {
        final int tag;
        final byte[] raw;
        final String utf8;

        CpEntry(int tag, byte[] raw, String utf8) {
            this.tag = tag;
            this.raw = raw;
            this.utf8 = utf8;
        }
    }

    private static final class RawMethod {
        int access;
        int nameIdx;
        int descIdx;
        final List<RawAttr> attrs = new ArrayList<>();
    }

    private static final class RawAttr {
        int nameIdx;
        byte[] data;
    }

    private static int addUtf8(List<CpEntry> cp, String s) throws IOException {
        for (int i = 1; i < cp.size(); i++) {
            CpEntry e = cp.get(i);
            if (e != null && e.tag == 1 && s.equals(e.utf8)) return i;
        }
        ByteArrayOutputStream baos = new ByteArrayOutputStream();
        DataOutputStream dos = new DataOutputStream(baos);
        dos.writeUTF(s);
        int idx = cp.size();
        cp.add(new CpEntry(1, baos.toByteArray(), s));
        return idx;
    }

    private static int addClass(List<CpEntry> cp, int nameIdx) {
        byte[] b = new byte[]{(byte) ((nameIdx >> 8) & 0xFF), (byte) (nameIdx & 0xFF)};
        int idx = cp.size();
        cp.add(new CpEntry(7, b, null));
        return idx;
    }

    private static int addNameAndType(List<CpEntry> cp, int nameIdx, int descIdx) {
        byte[] b = new byte[]{
            (byte) ((nameIdx >> 8) & 0xFF), (byte) (nameIdx & 0xFF),
            (byte) ((descIdx >> 8) & 0xFF), (byte) (descIdx & 0xFF)
        };
        int idx = cp.size();
        cp.add(new CpEntry(12, b, null));
        return idx;
    }

    private static int addMethodref(List<CpEntry> cp, int classIdx, int natIdx) {
        byte[] b = new byte[]{
            (byte) ((classIdx >> 8) & 0xFF), (byte) (classIdx & 0xFF),
            (byte) ((natIdx >> 8) & 0xFF), (byte) (natIdx & 0xFF)
        };
        int idx = cp.size();
        cp.add(new CpEntry(10, b, null));
        return idx;
    }

    private static byte[] rewriteSessionService(byte[] input) throws IOException {
        DataInputStream in = new DataInputStream(new ByteArrayInputStream(input));
        int magic = in.readInt();
        if (magic != 0xCAFEBABE) return null;
        int minor = in.readUnsignedShort();
        int major = in.readUnsignedShort();

        int cpCount = in.readUnsignedShort();
        List<CpEntry> cp = new ArrayList<>(cpCount + 24);
        cp.add(null);

        for (int i = 1; i < cpCount; i++) {
            int tag = in.readUnsignedByte();
            switch (tag) {
                case 1: {
                    int len = in.readUnsignedShort();
                    byte[] bytes = new byte[len];
                    in.readFully(bytes);
                    ByteArrayOutputStream raw = new ByteArrayOutputStream(len + 2);
                    DataOutputStream rd = new DataOutputStream(raw);
                    rd.writeShort(len);
                    rd.write(bytes);
                    cp.add(new CpEntry(tag, raw.toByteArray(), new String(bytes, StandardCharsets.UTF_8)));
                    break;
                }
                case 3: case 4: case 9: case 10: case 11: case 12: case 17: case 18: {
                    byte[] b = new byte[4];
                    in.readFully(b);
                    cp.add(new CpEntry(tag, b, null));
                    break;
                }
                case 5: case 6: {
                    byte[] b = new byte[8];
                    in.readFully(b);
                    cp.add(new CpEntry(tag, b, null));
                    cp.add(null);
                    i++;
                    break;
                }
                case 7: case 8: case 16: case 19: case 20: {
                    byte[] b = new byte[2];
                    in.readFully(b);
                    cp.add(new CpEntry(tag, b, null));
                    break;
                }
                case 15: {
                    byte[] b = new byte[3];
                    in.readFully(b);
                    cp.add(new CpEntry(tag, b, null));
                    break;
                }
                default:
                    throw new IOException("Unsupported CP tag: " + tag);
            }
        }

        // Add constant pool entries for both hook methods & cloned private names
        int hookClsIdx = addClass(cp, addUtf8(cp, "org/hikolauncher/cosmetic/HikoCosmeticHook"));
        int hookDescIdx = addUtf8(cp, "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
        int hookPackedRef = addMethodref(cp, hookClsIdx, addNameAndType(cp, addUtf8(cp, "getPackedTextures"), hookDescIdx));
        int hookUnpackRef = addMethodref(cp, hookClsIdx, addNameAndType(cp, addUtf8(cp, "unpackTextures"), hookDescIdx));

        int propClsIdx = addClass(cp, addUtf8(cp, "com/mojang/authlib/properties/Property"));
        int texClsIdx = addClass(cp, addUtf8(cp, "com/mojang/authlib/minecraft/MinecraftProfileTextures"));

        int origPackedNameIdx = addUtf8(cp, "hiko$orig$getPackedTextures");
        int origUnpackNameIdx = addUtf8(cp, "hiko$orig$unpackTextures");
        int codeAttrNameIdx = addUtf8(cp, "Code");

        ByteArrayOutputStream preMethods = new ByteArrayOutputStream();
        DataOutputStream preOut = new DataOutputStream(preMethods);

        preOut.writeShort(in.readUnsignedShort()); // access_flags
        preOut.writeShort(in.readUnsignedShort()); // this_class
        preOut.writeShort(in.readUnsignedShort()); // super_class

        int ifCount = in.readUnsignedShort();
        preOut.writeShort(ifCount);
        for (int i = 0; i < ifCount; i++) preOut.writeShort(in.readUnsignedShort());

        int fieldsCount = in.readUnsignedShort();
        preOut.writeShort(fieldsCount);
        for (int i = 0; i < fieldsCount; i++) {
            preOut.writeShort(in.readUnsignedShort());
            preOut.writeShort(in.readUnsignedShort());
            preOut.writeShort(in.readUnsignedShort());
            copyAttributes(in, preOut);
        }

        // Read all methods
        int methodsCount = in.readUnsignedShort();
        List<RawMethod> methods = new ArrayList<>(methodsCount + 2);
        int patchedCount = 0;
        for (int i = 0; i < methodsCount; i++) {
            RawMethod m = new RawMethod();
            m.access = in.readUnsignedShort();
            m.nameIdx = in.readUnsignedShort();
            m.descIdx = in.readUnsignedShort();
            int attrCount = in.readUnsignedShort();
            for (int a = 0; a < attrCount; a++) {
                RawAttr ra = new RawAttr();
                ra.nameIdx = in.readUnsignedShort();
                int len = in.readInt();
                ra.data = new byte[len];
                in.readFully(ra.data);
                m.attrs.add(ra);
            }

            String mName = (m.nameIdx < cp.size() && cp.get(m.nameIdx) != null) ? cp.get(m.nameIdx).utf8 : "";
            String mDesc = (m.descIdx < cp.size() && cp.get(m.descIdx) != null) ? cp.get(m.descIdx).utf8 : "";

            boolean isPacked = M_PACKED_NAME.equals(mName) && M_PACKED_DESC.equals(mDesc);
            boolean isUnpack = M_UNPACK_NAME.equals(mName) && M_UNPACK_DESC.equals(mDesc);

            if (isPacked || isUnpack) {
                // 1. Keep untouched original method under private synthetic name
                RawMethod origClone = new RawMethod();
                origClone.access = (m.access & ~0x0007) | 0x0002; // make private (keep final/synchronized if any)
                origClone.nameIdx = isPacked ? origPackedNameIdx : origUnpackNameIdx;
                origClone.descIdx = m.descIdx;
                origClone.attrs.addAll(m.attrs);
                methods.add(origClone);

                // 2. Replace public method body with 9-byte branchless delegate
                RawMethod wrapper = new RawMethod();
                wrapper.access = m.access;
                wrapper.nameIdx = m.nameIdx;
                wrapper.descIdx = m.descIdx;
                RawAttr codeAttr = new RawAttr();
                codeAttr.nameIdx = codeAttrNameIdx;
                codeAttr.data = buildDelegateCodeAttr(isPacked ? hookPackedRef : hookUnpackRef,
                                                      isPacked ? propClsIdx : texClsIdx);
                wrapper.attrs.add(codeAttr);
                methods.add(wrapper);
                patchedCount++;
            } else {
                methods.add(m);
            }
        }

        ByteArrayOutputStream tailAttrs = new ByteArrayOutputStream();
        DataOutputStream tailOut = new DataOutputStream(tailAttrs);
        copyAttributes(in, tailOut);

        if (patchedCount == 0) return null;

        ByteArrayOutputStream out = new ByteArrayOutputStream(input.length + 256);
        DataOutputStream dos = new DataOutputStream(out);
        dos.writeInt(0xCAFEBABE);
        dos.writeShort(minor);
        dos.writeShort(major);
        dos.writeShort(cp.size());
        for (int i = 1; i < cp.size(); i++) {
            CpEntry e = cp.get(i);
            if (e == null) continue;
            dos.writeByte(e.tag);
            dos.write(e.raw);
        }
        dos.write(preMethods.toByteArray());
        dos.writeShort(methods.size());
        for (RawMethod m : methods) {
            dos.writeShort(m.access);
            dos.writeShort(m.nameIdx);
            dos.writeShort(m.descIdx);
            dos.writeShort(m.attrs.size());
            for (RawAttr ra : m.attrs) {
                dos.writeShort(ra.nameIdx);
                dos.writeInt(ra.data.length);
                dos.write(ra.data);
            }
        }
        dos.write(tailAttrs.toByteArray());
        return out.toByteArray();
    }

    private static void copyAttributes(DataInputStream in, DataOutputStream out) throws IOException {
        int count = in.readUnsignedShort();
        out.writeShort(count);
        for (int i = 0; i < count; i++) {
            out.writeShort(in.readUnsignedShort());
            int len = in.readInt();
            out.writeInt(len);
            byte[] data = new byte[len];
            in.readFully(data);
            out.write(data);
        }
    }

    private static byte[] buildDelegateCodeAttr(int hookMethodRefIdx, int retClsIdx) throws IOException {
        ByteArrayOutputStream baos = new ByteArrayOutputStream(32);
        DataOutputStream dos = new DataOutputStream(baos);
        dos.writeShort(2); // max_stack = 2
        dos.writeShort(2); // max_locals = 2
        byte[] code = new byte[]{
            (byte) 0x2A, // aload_0
            (byte) 0x2B, // aload_1
            (byte) 0xB8, (byte) ((hookMethodRefIdx >> 8) & 0xFF), (byte) (hookMethodRefIdx & 0xFF), // invokestatic
            (byte) 0xC0, (byte) ((retClsIdx >> 8) & 0xFF), (byte) (retClsIdx & 0xFF),               // checkcast
            (byte) 0xB0  // areturn
        };
        dos.writeInt(code.length);
        dos.write(code);
        dos.writeShort(0);
        dos.writeShort(0);
        return baos.toByteArray();
    }
}
