/*
 * 极简 DEFLATE / gzip 解压（inflate）
 *
 * 结构参考 zlib 的 puff.c（公开领域的教学实现），为 MCU 做了三点简化：
 *   1. 不分配 32 KB 滑动窗口，直接用输出缓冲区回溯 —— 输出多长，
 *      回溯距离就不可能超过这个长度，所以这样是安全的；
 *   2. 所有表都放静态区，函数不占栈（板子栈只有 2 KB）；
 *   3. 不做 CRC 校验（HTTP 有 TLS 的完整性保护，够用）。
 */
#include "inflate.h"

#define MAXBITS     15
#define MAXLCODES   286
#define MAXDCODES   30
#define FIXLCODES   288
#define MAXCODES    (MAXLCODES + MAXDCODES)

/* 长度码 / 距离码的基值与额外位（RFC 1951 3.2.5） */
static const uint16_t length_base[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};

static const uint8_t length_extra[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};

static const uint16_t dist_base[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577
};

static const uint8_t dist_extra[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};

/* 码长码的传输顺序（RFC 1951 3.2.7） */
static const uint8_t clen_order[19] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
};

typedef struct
{
    const uint8_t *in;
    uint32_t in_len;
    uint32_t in_pos;      /* 已从 in 取走的字节 */
    uint32_t bit_buf;     /* 位缓冲（低位在前） */
    uint8_t  bit_cnt;
    uint8_t *out;
    uint32_t out_max;     /* 可写上限（已扣除结尾的 '\0'） */
    uint32_t out_len;
    uint8_t  error;
} InflateState;

/* 静态工作表，避免占用栈 */
static uint16_t lit_count[MAXBITS + 1];
static uint16_t lit_symbol[MAXLCODES];
static uint16_t dist_count[MAXBITS + 1];
static uint16_t dist_symbol[MAXDCODES];
static uint16_t clen_count[MAXBITS + 1];
static uint16_t clen_symbol[19];
static uint8_t  code_length[MAXCODES];

/* 取 need 位（低位在前），s->error 置位表示数据提前结束 */
static uint32_t inflate_bits(InflateState *s, uint8_t need)
{
    uint32_t value = s->bit_buf;

    while(s->bit_cnt < need)
    {
        if(s->in_pos >= s->in_len)
        {
            s->error = 1;
            return 0;
        }

        value |= (uint32_t)s->in[s->in_pos++] << s->bit_cnt;
        s->bit_cnt = (uint8_t)(s->bit_cnt + 8u);
    }

    s->bit_buf = value >> need;
    s->bit_cnt = (uint8_t)(s->bit_cnt - need);

    return value & ((1UL << need) - 1UL);
}

/* 按字节取（stored 块用），先吃掉位缓冲里残留的整字节 */
static uint8_t inflate_byte(InflateState *s)
{
    if(s->bit_cnt >= 8u)
    {
        uint8_t value = (uint8_t)(s->bit_buf & 0xFFu);

        s->bit_buf >>= 8;
        s->bit_cnt = (uint8_t)(s->bit_cnt - 8u);

        return value;
    }

    if(s->in_pos >= s->in_len)
    {
        s->error = 1;
        return 0;
    }

    return s->in[s->in_pos++];
}

/*
 * 由码长表构造规范 Huffman 解码表。
 * count[len] = 长度为 len 的码字个数；symbol[] 按码字顺序存放符号。
 */
static int inflate_build(uint16_t *count, uint16_t *symbol,
                         const uint8_t *length, uint16_t n)
{
    uint16_t offsets[MAXBITS + 1];
    uint16_t len;
    uint16_t sym;
    int left;

    for(len = 0; len <= MAXBITS; len++)
    {
        count[len] = 0;
    }

    for(sym = 0; sym < n; sym++)
    {
        count[length[sym]]++;
    }

    if(count[0] == n)
    {
        return 0;       /* 整张表都是 0 长度：空表，合法 */
    }

    /* 检查是否过订阅（Kraft 不等式） */
    left = 1;

    for(len = 1; len <= MAXBITS; len++)
    {
        left <<= 1;
        left -= (int)count[len];

        if(left < 0)
        {
            return -1;
        }
    }

    offsets[1] = 0;

    for(len = 1; len < MAXBITS; len++)
    {
        offsets[len + 1] = (uint16_t)(offsets[len] + count[len]);
    }

    for(sym = 0; sym < n; sym++)
    {
        if(length[sym] != 0)
        {
            symbol[offsets[length[sym]]++] = sym;
        }
    }

    return left;
}

/* 解一个 Huffman 符号 */
static int inflate_decode(InflateState *s, const uint16_t *count, const uint16_t *symbol)
{
    int len;
    int code = 0;
    int first = 0;
    int index = 0;
    int cnt;

    for(len = 1; len <= MAXBITS; len++)
    {
        uint32_t bit = inflate_bits(s, 1);

        if(s->error)
        {
            return -1;
        }

        code |= (int)bit;

        cnt = (int)count[len];

        if(code - cnt < first)
        {
            return (int)symbol[index + (code - first)];
        }

        index += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }

    return -1;
}

/* 解码一段 Huffman 数据（literal/length + distance） */
static int inflate_codes(InflateState *s)
{
    for(;;)
    {
        int sym = inflate_decode(s, lit_count, lit_symbol);

        if(sym < 0)
        {
            return -1;
        }

        if(sym < 256)
        {
            if(s->out_len >= s->out_max)
            {
                return -1;
            }

            s->out[s->out_len++] = (uint8_t)sym;
        }
        else if(sym == 256)
        {
            return 0;       /* 块结束 */
        }
        else
        {
            int len;
            int dsym;
            int dist;

            sym -= 257;

            if(sym >= 29)
            {
                return -1;
            }

            len = (int)length_base[sym] + (int)inflate_bits(s, length_extra[sym]);

            if(s->error)
            {
                return -1;
            }

            dsym = inflate_decode(s, dist_count, dist_symbol);

            if(dsym < 0 || dsym >= 30)
            {
                return -1;
            }

            dist = (int)dist_base[dsym] + (int)inflate_bits(s, dist_extra[dsym]);

            if(s->error)
            {
                return -1;
            }

            /* 回溯距离不能超过已解出的字节数 */
            if((uint32_t)dist > s->out_len)
            {
                return -1;
            }

            if(s->out_len + (uint32_t)len > s->out_max)
            {
                return -1;
            }

            while(len-- > 0)
            {
                s->out[s->out_len] = s->out[s->out_len - (uint32_t)dist];
                s->out_len++;
            }
        }
    }
}

/* 固定 Huffman 表（RFC 1951 3.2.6） */
static void inflate_fixed(InflateState *s)
{
    uint16_t sym;

    for(sym = 0; sym < FIXLCODES; sym++)
    {
        if(sym < 144)
        {
            code_length[sym] = 8;
        }
        else if(sym < 256)
        {
            code_length[sym] = 9;
        }
        else if(sym < 280)
        {
            code_length[sym] = 7;
        }
        else
        {
            code_length[sym] = 8;
        }
    }

    (void)inflate_build(lit_count, lit_symbol, code_length, FIXLCODES);

    for(sym = 0; sym < MAXDCODES; sym++)
    {
        code_length[sym] = 5;
    }

    (void)inflate_build(dist_count, dist_symbol, code_length, MAXDCODES);

    (void)s;
}

/* 动态 Huffman 表 */
static int inflate_dynamic(InflateState *s)
{
    uint16_t hlit = (uint16_t)(inflate_bits(s, 5) + 257u);
    uint16_t hdist = (uint16_t)(inflate_bits(s, 5) + 1u);
    uint16_t hclen = (uint16_t)(inflate_bits(s, 4) + 4u);
    uint16_t i;
    uint16_t index;

    if(s->error || hlit > MAXLCODES || hdist > MAXDCODES)
    {
        return -1;
    }

    for(i = 0; i < MAXCODES; i++)
    {
        code_length[i] = 0;
    }

    for(i = 0; i < hclen; i++)
    {
        code_length[clen_order[i]] = (uint8_t)inflate_bits(s, 3);
    }

    if(s->error)
    {
        return -1;
    }

    if(inflate_build(clen_count, clen_symbol, code_length, 19) < 0)
    {
        return -1;
    }

    /* 用码长码解出 literal/length 与 distance 的码长 */
    index = 0;

    while(index < (uint16_t)(hlit + hdist))
    {
        int sym = inflate_decode(s, clen_count, clen_symbol);
        uint8_t value = 0;
        uint16_t repeat;

        if(sym < 0)
        {
            return -1;
        }

        if(sym < 16)
        {
            code_length[index++] = (uint8_t)sym;
            continue;
        }

        if(sym == 16)
        {
            if(index == 0)
            {
                return -1;
            }

            value = code_length[index - 1];
            repeat = (uint16_t)(3u + inflate_bits(s, 2));
        }
        else if(sym == 17)
        {
            repeat = (uint16_t)(3u + inflate_bits(s, 3));
        }
        else
        {
            repeat = (uint16_t)(11u + inflate_bits(s, 7));
        }

        if(s->error)
        {
            return -1;
        }

        while(repeat-- > 0)
        {
            if(index >= (uint16_t)(hlit + hdist))
            {
                return -1;
            }

            code_length[index++] = value;
        }
    }

    if(inflate_build(lit_count, lit_symbol, code_length, hlit) < 0)
    {
        return -1;
    }

    if(inflate_build(dist_count, dist_symbol, &code_length[hlit], hdist) < 0)
    {
        return -1;
    }

    return 0;
}

/* stored 块：字节对齐后直接拷贝 LEN 个字节 */
static int inflate_stored(InflateState *s)
{
    uint8_t drop = (uint8_t)(s->bit_cnt & 7u);
    uint16_t len;
    uint16_t nlen;

    s->bit_buf >>= drop;
    s->bit_cnt = (uint8_t)(s->bit_cnt - drop);

    len  = inflate_byte(s);
    len |= (uint16_t)((uint16_t)inflate_byte(s) << 8);
    nlen  = inflate_byte(s);
    nlen |= (uint16_t)((uint16_t)inflate_byte(s) << 8);

    if(s->error)
    {
        return -1;
    }

    if((uint16_t)(len ^ 0xFFFFu) != nlen)
    {
        return -1;
    }

    while(len-- > 0)
    {
        uint8_t byte = inflate_byte(s);

        if(s->error || s->out_len >= s->out_max)
        {
            return -1;
        }

        s->out[s->out_len++] = byte;
    }

    return 0;
}

int Inflate_Raw(const uint8_t *src, uint16_t src_len, char *dst, uint16_t dst_max)
{
    InflateState s;
    int ret;

    if(src == 0 || dst == 0 || dst_max < 2)
    {
        return -1;
    }

    s.in = src;
    s.in_len = src_len;
    s.in_pos = 0;
    s.bit_buf = 0;
    s.bit_cnt = 0;
    s.out = (uint8_t *)dst;
    s.out_max = (uint32_t)(dst_max - 1);
    s.out_len = 0;
    s.error = 0;

    do
    {
        uint32_t last = inflate_bits(&s, 1);
        uint32_t type = inflate_bits(&s, 2);

        if(s.error)
        {
            return -1;
        }

        if(type == 0)
        {
            ret = inflate_stored(&s);
        }
        else if(type == 1)
        {
            inflate_fixed(&s);
            ret = inflate_codes(&s);
        }
        else if(type == 2)
        {
            ret = inflate_dynamic(&s);

            if(ret == 0)
            {
                ret = inflate_codes(&s);
            }
        }
        else
        {
            return -3;      /* 保留块类型：数据不是 deflate */
        }

        if(ret != 0)
        {
            return (ret < 0) ? -4 : ret;    /* -4：数据非法或输出缓冲不足 */
        }

        if(last != 0)
        {
            break;
        }
    } while(1);

    dst[s.out_len] = '\0';

    return (int)s.out_len;
}

int Inflate_Unpack(const uint8_t *src, uint16_t src_len, char *dst, uint16_t dst_max)
{
    uint16_t pos = 10;
    uint8_t flags;

    if(src == 0 || src_len < 2)
    {
        return -2;
    }

    /* gzip：1F 8B 08 <FLG> ... */
    if(src[0] == 0x1F && src[1] == 0x8B && src_len >= 18)
    {
        if(src[2] != 0x08)
        {
            return -2;      /* 非 deflate 压缩方法 */
        }

        flags = src[3];

        if((flags & 0x04u) != 0)        /* FEXTRA */
        {
            uint16_t xlen;

            if((uint16_t)(pos + 2u) > src_len)
            {
                return -2;
            }

            xlen = (uint16_t)((uint16_t)src[pos] | ((uint16_t)src[pos + 1] << 8));
            pos = (uint16_t)(pos + 2u + xlen);
        }

        if((flags & 0x08u) != 0)        /* FNAME */
        {
            while(pos < src_len && src[pos] != 0)
            {
                pos++;
            }

            pos++;
        }

        if((flags & 0x10u) != 0)        /* FCOMMENT */
        {
            while(pos < src_len && src[pos] != 0)
            {
                pos++;
            }

            pos++;
        }

        if((flags & 0x02u) != 0)        /* FHCRC */
        {
            pos = (uint16_t)(pos + 2u);
        }

        if(pos >= src_len)
        {
            return -2;
        }

        return Inflate_Raw(&src[pos], (uint16_t)(src_len - pos), dst, dst_max);
    }

    /* zlib：0x78 <FLG>，跳过 2 字节头 */
    if((src[0] & 0x0Fu) == 0x08 && src_len > 2)
    {
        return Inflate_Raw(&src[2], (uint16_t)(src_len - 2), dst, dst_max);
    }

    /* 裸 deflate */
    return Inflate_Raw(src, src_len, dst, dst_max);
}
