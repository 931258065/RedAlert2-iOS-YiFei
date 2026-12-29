    /* Process a row prefix without crossing a scheduler yield. Leave the
       final pixel to the lifted code for register, flags and stack state. */
    {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        uint32_t count = MEM32(ebp-0x20);
        uint32_t height = MEM32(ebp+0x10);
        uint32_t room = g_backedges < RECOMP_YIELD_EVERY ?
            RECOMP_YIELD_EVERY - g_backedges - 1 : 0;
        if (count > 1 && count <= ebx && room && ebx <= 8192 &&
            height && height <= 8192 && esi <= 256 && _fp_top == 0) {
            uint32_t n = count-1 < room ? count-1 : room;
            uint32_t dst = MEM32(ebp-0x14), src = MEM32(ebp-0x40);
            uint32_t stride = MEM32(ebp+0x18);
            double x = *(float*)ADDR(ebp-4), y = *(float*)ADDR(ebp-8);
            double cx = *(float*)ADDR(ebp-12), cy = *(float*)ADDR(ebp-16);
            double yy = *(float*)ADDR(ebp-0x2C), radius = *(float*)ADDR(ebp-0x30);
            uint16_t cw = MEM16(0x822D80);
            uint32_t i = 0;
            for (; i < n; ++i) {
                double k = (*(float*)ADDR(0x7E2AC8) - (x*x + yy)/radius) * *(float*)ADDR(0x7EAA00);
                double angle = (float)(*(float*)ADDR(0xA9FAA0) * k * k);
                double ca = angle * *(float*)ADDR(0x8223B4);
                double sa = angle * *(float*)ADDR(0x8223B0);
                if (!(fabs(ca) < 2147483647.0 && fabs(sa) < 2147483647.0)) break;
                int a = (int)fp_round_cw(ca,cw), b = (int)fp_round_cw(sa,cw);
                unsigned ci = (a/2 & 8191) + 2048, si = b/2 & 8191;
                ci += (a & 1) && ci < 10239;
                si += (b & 1) && si < 8191;
                double co = *(float*)ADDR(0x84F084 + 4*ci);
                double sn = *(float*)ADDR(0x84F084 + 4*si);
                int u = (int)fp_round_cw((float)(co*x + sn*y + cx),cw);
                int v = (int)fp_round_cw((float)(co*y - sn*x + cy),cw);
                u = u<0 ? 0 : u>=(int)ebx ? (int)ebx-1 : u;
                v = v<0 ? 0 : v>=(int)height ? (int)height-1 : v;
                uint32_t rgb = MEM16(src + 2*(stride*v+u));
                unsigned r = rgb>>11, g = (rgb>>5)&63, bl = rgb&31;
                r += ((31-r)*esi)>>8;
                g += ((63-g)*esi)>>8;
                bl += ((31-bl)*esi)>>8;
                MEM16(dst+2*i) = (uint16_t)((r<<11)|(g<<5)|bl);
                x = (float)(x + *(float*)ADDR(0x7E2AC8));
            }
            MEM32(ebp-0x20) = count-i;
            MEM32(ebp-0x14) = dst+2*i;
            *(float*)ADDR(ebp-4) = (float)x;
            g_backedges += i;
        }
    }
