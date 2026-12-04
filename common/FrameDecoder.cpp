#include "FrameDecoder.h"

namespace LockerProtocol {

QList<DecodeResult> FrameDecoder::feed(QByteArrayView chunk)
{
    QList<DecodeResult> results;
    while (!fatal && !chunk.isEmpty()) {
        const qsizetype newline = chunk.indexOf('\n');
        const qsizetype length = newline < 0 ? chunk.size() : newline;
        const auto content = chunk.first(length);
        // 最多额外保留一个分隔 CR，下一块数据仍必须以 LF 结束。
        const bool endsWithCr = !content.isEmpty() ? content.back() == '\r'
            : !pending.isEmpty() && pending.back() == '\r';
        const qsizetype limit = MaxFrameBytes + (endsWithCr ? 1 : 0);
        if (length > limit - pending.size()) {
            fatal = true;
            pending.clear();
            results.append({std::nullopt, {ErrorCode::FrameTooLong, QStringLiteral("frame exceeds 64 KiB")}});
            break;
        }
        pending.append(content.data(), content.size());
        if (newline < 0) {
            break;
        }
        if (pending.endsWith('\r')) {
            pending.chop(1);
        }
        results.append(decode(pending));
        pending.clear();
        chunk = chunk.sliced(newline + 1);
    }
    return results;
}

} // namespace LockerProtocol
