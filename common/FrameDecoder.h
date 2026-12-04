#pragma once

#include "Protocol.h"

#include <QList>

namespace LockerProtocol {

class FrameDecoder {
public:
    // 每个连接持有一个实例。结果按输入顺序排列；超长后必须关闭该连接。
    QList<DecodeResult> feed(QByteArrayView chunk);
    bool mustDisconnect() const { return fatal; }

private:
    QByteArray pending;
    bool fatal = false;
};

} // namespace LockerProtocol
