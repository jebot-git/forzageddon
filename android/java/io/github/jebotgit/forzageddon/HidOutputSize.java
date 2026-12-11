package io.github.jebotgit.forzageddon;

/** Size in bytes of an unnumbered HID Output report, including constant padding. */
final class HidOutputSize {
    static int parse(byte[] descriptor) {
        int bits = 0, size = 0, count = 0, depth = 0;
        int[][] stack = new int[8][2];
        for (int i = 0; i < descriptor.length;) {
            int prefix = descriptor[i++] & 255;
            if (prefix == 0xfe) {
                if (i + 2 > descriptor.length) return 0;
                int length = descriptor[i] & 255;
                i += 2 + length;
                if (i > descriptor.length) return 0;
                continue;
            }
            int length = prefix & 3;
            if (length == 3) length = 4;
            if (i + length > descriptor.length) return 0;
            int value = 0;
            for (int j = 0; j < length; j++) value |= (descriptor[i++] & 255) << (j * 8);
            switch (prefix & 0xfc) {
                case 0x74: size = value; break; // Global Report Size
                case 0x94: count = value; break; // Global Report Count
                case 0x84: return 0; // Report ID
                case 0xa4: // Global Push
                    if (depth == stack.length) return 0;
                    stack[depth][0] = size;
                    stack[depth++][1] = count;
                    break;
                case 0xb4: // Global Pop
                    if (depth == 0) return 0;
                    size = stack[--depth][0];
                    count = stack[depth][1];
                    break;
                case 0x90: // Main Output
                    if (size <= 0 || count <= 0 || (long)size * count > 512 - bits) return 0;
                    bits += size * count;
                    break;
                default: break;
            }
        }
        return depth == 0 ? (bits + 7) / 8 : 0;
    }

    private HidOutputSize() { }
}
