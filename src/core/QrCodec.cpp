#include "core/QrCodec.h"

#include <QColor>
#include <QPainter>

#include <algorithm>
#include <array>

namespace QrCodec {

namespace {

struct VersionSpec {
    int version;
    int ecPerBlock;
    int blocksA;
    int dataA;
    int blocksB;
    int dataB;
};

// ECC level M block layout, versions 1-10 (ISO/IEC 18004 Table 9).
constexpr VersionSpec kSpecs[] = {
    {1, 10, 1, 16, 0, 0},
    {2, 16, 1, 28, 0, 0},
    {3, 26, 1, 44, 0, 0},
    {4, 18, 2, 32, 0, 0},
    {5, 24, 2, 43, 0, 0},
    {6, 16, 4, 27, 0, 0},
    {7, 18, 4, 31, 0, 0},
    {8, 22, 2, 38, 2, 39},
    {9, 22, 3, 36, 2, 37},
    {10, 26, 4, 43, 1, 44},
};

int dataCodewords(const VersionSpec &spec)
{
    return spec.blocksA * spec.dataA + spec.blocksB * spec.dataB;
}

QVector<int> alignmentPositions(int version)
{
    switch (version) {
    case 1: return {};
    case 2: return {6, 18};
    case 3: return {6, 22};
    case 4: return {6, 26};
    case 5: return {6, 30};
    case 6: return {6, 34};
    case 7: return {6, 22, 38};
    case 8: return {6, 24, 42};
    case 9: return {6, 26, 46};
    case 10: return {6, 28, 50};
    default: return {};
    }
}

int highestBit(int value)
{
    int bit = -1;
    while (value != 0) {
        ++bit;
        value >>= 1;
    }
    return bit;
}

int bchRemainder(int value, int poly)
{
    const int polyMsb = highestBit(poly);
    for (int i = highestBit(value); i >= polyMsb; --i) {
        if (value & (1 << i))
            value ^= poly << (i - polyMsb);
    }
    return value;
}

int gfMultiply(int x, int y)
{
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return z & 0xFF;
}

QVector<int> rsDivisor(int degree)
{
    QVector<int> result(degree, 0);
    result[degree - 1] = 1;
    int root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < result.size(); ++j) {
            result[j] = gfMultiply(result[j], root);
            if (j + 1 < result.size())
                result[j] ^= result[j + 1];
        }
        root = gfMultiply(root, 0x02);
    }
    return result;
}

QVector<int> rsRemainder(const QVector<int> &data, const QVector<int> &divisor)
{
    QVector<int> result(divisor.size(), 0);
    for (int b : data) {
        const int factor = (b ^ result[0]) & 0xFF;
        for (int i = 1; i < result.size(); ++i)
            result[i - 1] = result[i];
        result[result.size() - 1] = 0;
        for (int i = 0; i < result.size(); ++i)
            result[i] ^= gfMultiply(divisor[i], factor);
    }
    return result;
}

int formatBitsForMask(int mask)
{
    // ECL M = 00, then 3 mask bits -> 5 data bits.
    const int data = mask;
    const int rem = bchRemainder(data << 10, 0x537);
    return ((data << 10) | rem) ^ 0x5412;
}

int versionBits(int version)
{
    return (version << 12) | bchRemainder(version << 12, 0x1F25);
}

bool maskCondition(int mask, int row, int col)
{
    switch (mask) {
    case 0: return (row + col) % 2 == 0;
    case 1: return row % 2 == 0;
    case 2: return col % 3 == 0;
    case 3: return (row + col) % 3 == 0;
    case 4: return (row / 2 + col / 3) % 2 == 0;
    case 5: return (row * col) % 2 + (row * col) % 3 == 0;
    case 6: return ((row * col) % 2 + (row * col) % 3) % 2 == 0;
    case 7: return ((row + col) % 2 + (row * col) % 3) % 2 == 0;
    default: return false;
    }
}

using Grid = QVector<QVector<bool>>;

bool getBit(int value, int index)
{
    return ((value >> index) & 1) != 0;
}

struct Canvas {
    int n = 0;
    Grid module;
    Grid function;

    void setFunction(int x, int y, bool dark)
    {
        if (x < 0 || y < 0 || x >= n || y >= n)
            return;
        module[y][x] = dark;
        function[y][x] = true;
    }
};

void drawFinderPattern(Canvas &c, int cx, int cy)
{
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const int dist = qMax(qAbs(dx), qAbs(dy));
            c.setFunction(cx + dx, cy + dy, dist != 2 && dist != 4);
        }
    }
}

void drawAlignmentPattern(Canvas &c, int cx, int cy)
{
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int x = cx + dx;
            const int y = cy + dy;
            if (x < 0 || y < 0 || x >= c.n || y >= c.n)
                continue;
            if (c.function[y][x])
                continue;
            const int dist = qMax(qAbs(dx), qAbs(dy));
            c.setFunction(x, y, dist != 1);
        }
    }
}

void drawFormatBits(Canvas &c, int mask)
{
    const int bits = formatBitsForMask(mask);
    // First copy around the top-left finder.
    for (int i = 0; i <= 5; ++i)
        c.setFunction(8, i, getBit(bits, i));
    c.setFunction(8, 7, getBit(bits, 6));
    c.setFunction(8, 8, getBit(bits, 7));
    c.setFunction(7, 8, getBit(bits, 8));
    for (int i = 9; i <= 14; ++i)
        c.setFunction(14 - i, 8, getBit(bits, i));
    // Second copy along the bottom-left / top-right finders.
    for (int i = 0; i <= 7; ++i)
        c.setFunction(c.n - 1 - i, 8, getBit(bits, i));
    for (int i = 8; i <= 14; ++i)
        c.setFunction(8, c.n - 15 + i, getBit(bits, i));
    c.setFunction(8, c.n - 8, true); // fixed dark module
}

void drawVersionBits(Canvas &c, int version)
{
    if (version < 7)
        return;
    const int bits = versionBits(version);
    for (int i = 0; i < 18; ++i) {
        const bool dark = getBit(bits, i);
        const int a = c.n - 11 + i % 3;
        const int b = i / 3;
        c.setFunction(a, b, dark);
        c.setFunction(b, a, dark);
    }
}

long penaltyScore(const Grid &m)
{
    const int n = m.size();
    long score = 0;
    // Rule 1: runs of >= 5 same-colored modules in rows and columns.
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            if (x > 0 && m[y][x] == m[y][x - 1])
                continue;
            int len = 1;
            while (x + len < n && m[y][x + len] == m[y][x])
                ++len;
            if (len >= 5)
                score += 3 + (len - 5);
        }
    }
    for (int x = 0; x < n; ++x) {
        for (int y = 0; y < n; ++y) {
            if (y > 0 && m[y][x] == m[y - 1][x])
                continue;
            int len = 1;
            while (y + len < n && m[y + len][x] == m[y][x])
                ++len;
            if (len >= 5)
                score += 3 + (len - 5);
        }
    }
    // Rule 2: 2x2 blocks of the same color.
    for (int y = 0; y + 1 < n; ++y) {
        for (int x = 0; x + 1 < n; ++x) {
            const bool v = m[y][x];
            if (m[y][x + 1] == v && m[y + 1][x] == v && m[y + 1][x + 1] == v)
                score += 3;
        }
    }
    // Rule 3: finder-like 1:1:3:1:1 patterns with 4 light modules on either side.
    const bool pattern[7] = {true, false, true, true, true, false, true};
    auto matchesH = [&](int y, int x) {
        for (int k = 0; k < 7; ++k) {
            if (m[y][x + k] != pattern[k])
                return false;
        }
        return true;
    };
    auto matchesV = [&](int y, int x) {
        for (int k = 0; k < 7; ++k) {
            if (m[y + k][x] != pattern[k])
                return false;
        }
        return true;
    };
    auto lightRun = [&](int y, int x, int dx, int dy, int count) {
        for (int k = 0; k < count; ++k) {
            const int yy = y + dy * k;
            const int xx = x + dx * k;
            if (xx < 0 || yy < 0 || xx >= n || yy >= n)
                return false;
            if (m[yy][xx])
                return false;
        }
        return true;
    };
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x + 7 <= n; ++x) {
            if (!matchesH(y, x))
                continue;
            if (lightRun(y, x - 1, -1, 0, 4) || lightRun(y, x + 7, 1, 0, 4))
                score += 40;
        }
    }
    for (int x = 0; x < n; ++x) {
        for (int y = 0; y + 7 <= n; ++y) {
            if (!matchesV(y, x))
                continue;
            if (lightRun(y - 1, x, 0, -1, 4) || lightRun(y + 7, x, 0, 1, 4))
                score += 40;
        }
    }
    // Rule 4: dark module proportion.
    int dark = 0;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            if (m[y][x])
                ++dark;
        }
    }
    const int total = n * n;
    const int percent = dark * 100 / total;
    const int prevMultiple = percent / 5 * 5;
    const int nextMultiple = prevMultiple + 5;
    score += 10 * qMin(qAbs(prevMultiple - 50), qAbs(nextMultiple - 50)) / 5;
    return score;
}

} // namespace

QVector<QVector<bool>> matrix(const QString &text, QString *error, int forcedMask)
{
    const QByteArray bytes = text.toUtf8();
    const VersionSpec *spec = nullptr;
    for (const VersionSpec &candidate : kSpecs) {
        const int lengthBits = candidate.version <= 9 ? 8 : 16;
        const int neededBits = 4 + lengthBits + 8 * int(bytes.size());
        if (neededBits <= dataCodewords(candidate) * 8) {
            spec = &candidate;
            break;
        }
    }
    if (!spec) {
        if (error)
            *error = QStringLiteral("text too long for QR version 10-M");
        return {};
    }
    const int version = spec->version;
    const int capacity = dataCodewords(*spec);
    const int lengthBits = version <= 9 ? 8 : 16;

    // Build the bit stream: mode 0100, character count, data bytes.
    QVector<bool> bits;
    bits.reserve(capacity * 8);
    auto appendBits = [&bits](int value, int count) {
        for (int i = count - 1; i >= 0; --i)
            bits.append(((value >> i) & 1) != 0);
    };
    appendBits(0x4, 4);
    appendBits(int(bytes.size()), lengthBits);
    for (char c : bytes)
        appendBits(int(static_cast<unsigned char>(c)), 8);
    const int capacityBits = capacity * 8;
    const int terminator = qMin(4, capacityBits - bits.size());
    for (int i = 0; i < terminator; ++i)
        bits.append(false);
    while (bits.size() % 8 != 0)
        bits.append(false);
    QVector<int> dataCodewordsVec;
    dataCodewordsVec.reserve(capacity);
    for (int i = 0; i < bits.size(); i += 8) {
        int byte = 0;
        for (int k = 0; k < 8; ++k)
            byte = (byte << 1) | (bits.at(i + k) ? 1 : 0);
        dataCodewordsVec.append(byte);
    }
    bool useEc = true;
    while (dataCodewordsVec.size() < capacity) {
        dataCodewordsVec.append(useEc ? 0xEC : 0x11);
        useEc = !useEc;
    }

    // Split into blocks and compute Reed-Solomon ECC per block.
    struct Block {
        QVector<int> data;
        QVector<int> ec;
    };
    QVector<Block> blocks;
    int cursor = 0;
    for (int i = 0; i < spec->blocksA; ++i) {
        Block block;
        block.data = dataCodewordsVec.mid(cursor, spec->dataA);
        cursor += spec->dataA;
        blocks.push_back(block);
    }
    for (int i = 0; i < spec->blocksB; ++i) {
        Block block;
        block.data = dataCodewordsVec.mid(cursor, spec->dataB);
        cursor += spec->dataB;
        blocks.push_back(block);
    }
    const QVector<int> divisor = rsDivisor(spec->ecPerBlock);
    int maxData = 0;
    for (Block &block : blocks) {
        block.ec = rsRemainder(block.data, divisor);
        maxData = qMax(maxData, block.data.size());
    }
    QVector<int> codewords;
    codewords.reserve(capacity + spec->ecPerBlock * blocks.size());
    for (int i = 0; i < maxData; ++i) {
        for (const Block &block : blocks) {
            if (i < block.data.size())
                codewords.append(block.data.at(i));
        }
    }
    for (int i = 0; i < spec->ecPerBlock; ++i) {
        for (const Block &block : blocks)
            codewords.append(block.ec.at(i));
    }

    // Function patterns.
    const int n = 17 + 4 * version;
    Canvas canvas;
    canvas.n = n;
    canvas.module.assign(n, QVector<bool>(n, false));
    canvas.function.assign(n, QVector<bool>(n, false));

    for (int i = 0; i < n; ++i) {
        canvas.setFunction(6, i, i % 2 == 0);
        canvas.setFunction(i, 6, i % 2 == 0);
    }
    drawFinderPattern(canvas, 3, 3);
    drawFinderPattern(canvas, n - 4, 3);
    drawFinderPattern(canvas, 3, n - 4);
    const QVector<int> positions = alignmentPositions(version);
    for (int i = 0; i < positions.size(); ++i) {
        for (int j = 0; j < positions.size(); ++j) {
            if ((i == 0 && j == 0) || (i == 0 && j == positions.size() - 1)
                || (i == positions.size() - 1 && j == 0))
                continue;
            drawAlignmentPattern(canvas, positions.at(i), positions.at(j));
        }
    }
    drawVersionBits(canvas, version);
    // Reserve the format-information modules before data placement (their
    // values are rewritten per candidate mask below); otherwise data bits
    // would be placed into cells that format info later overwrites.
    drawFormatBits(canvas, 0);

    // Data placement (zigzag, skipping the timing column).
    int bitIndex = 0;
    const int totalBits = codewords.size() * 8;
    bool upward = true;
    for (int right = n - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;
        for (int vert = 0; vert < n; ++vert) {
            const int y = upward ? (n - 1 - vert) : vert;
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                if (canvas.function[y][x])
                    continue;
                if (bitIndex < totalBits) {
                    canvas.module[y][x] =
                        ((codewords.at(bitIndex >> 3) >> (7 - (bitIndex & 7))) & 1) != 0;
                    ++bitIndex;
                }
            }
        }
        upward = !upward;
    }

    // Choose the mask with the lowest penalty.
    Grid best;
    long bestPenalty = -1;
    const int maskStart = (forcedMask >= 0 && forcedMask < 8) ? forcedMask : 0;
    const int maskEnd = (forcedMask >= 0 && forcedMask < 8) ? forcedMask : 7;
    for (int mask = maskStart; mask <= maskEnd; ++mask) {
        Canvas trial = canvas;
        for (int y = 0; y < n; ++y) {
            for (int x = 0; x < n; ++x) {
                if (!trial.function[y][x] && maskCondition(mask, y, x))
                    trial.module[y][x] = !trial.module[y][x];
            }
        }
        drawFormatBits(trial, mask);
        const long penalty = penaltyScore(trial.module);
        if (bestPenalty < 0 || penalty < bestPenalty) {
            bestPenalty = penalty;
            best = trial.module;
        }
    }
    return best;
}

QImage render(const QString &text, int modulePixels, QString *error)
{
    const QVector<QVector<bool>> m = matrix(text, error);
    if (m.isEmpty())
        return {};
    const int n = m.size();
    const int px = qMax(1, modulePixels);
    const int margin = 4;
    const int size = (n + margin * 2) * px;
    QImage image(size, size, QImage::Format_RGB32);
    image.fill(Qt::white);
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            if (!m.at(y).at(x))
                continue;
            for (int dy = 0; dy < px; ++dy) {
                auto *line = reinterpret_cast<QRgb *>(image.scanLine((margin + y) * px + dy));
                for (int dx = 0; dx < px; ++dx)
                    line[(margin + x) * px + dx] = qRgb(0, 0, 0);
            }
        }
    }
    return image;
}

} // namespace QrCodec
