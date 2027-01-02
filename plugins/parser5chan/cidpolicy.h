#ifndef FIVECHAN_CIDPOLICY_H
#define FIVECHAN_CIDPOLICY_H

#include <QString>

// The v1.2.5 dump contains an access violation inside Qt's regexp matcher
// during a live 5chan rescan. Avoid constructing QRegExp in the CID hot path.
// Validate multihash encodings using simple ASCII checks; do not allocate,
// compile patterns or retain shared Qt regex state.
namespace FivechanCidPolicy {
inline bool base58(char ch) {
    return (ch >= '1' && ch <= '9') ||
           (ch >= 'A' && ch <= 'H') ||
           (ch >= 'J' && ch <= 'N') ||
           (ch >= 'P' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'k') ||
           (ch >= 'm' && ch <= 'z');
}

inline bool cid(const QString &value) {
    if (value.size() == 46 && value.at(0) == QLatin1Char('Q') &&
            value.at(1) == QLatin1Char('m')) {
        for (int i=2; i<value.size(); ++i)
            if (!base58(value.at(i).toLatin1())) return false;
        return true;
    }
    if (value.size() >= 24 && value.size() <= 114 &&
            value.startsWith(QLatin1String("bafy"))) {
        for (int i=4; i<value.size(); ++i) {
            const ushort ch=value.at(i).unicode();
            if (!((ch >= 'a' && ch <= 'z') || (ch >= '2' && ch <= '7')))
                return false;
        }
        return true;
    }
    return false;
}

inline bool publicKey(const QString &value) {
    if (value.size()<20 || value.size()>120) return false;
    for (const QChar c : value) {
        const ushort ch=c.unicode();
        if (!((ch>='a' && ch<='z') || (ch>='A' && ch<='Z') ||
              (ch>='0' && ch<='9'))) return false;
    }
    return true;
}

inline bool contentPath(const QString &path) {
    if (!(path.startsWith(QLatin1String("/ipfs/")) ||
          path.startsWith(QLatin1String("/ipns/"))))
        return false;
    const int start=path.startsWith(QLatin1String("/ipfs/")) ? 6 : 6;
    if (path.size()<=start) return false;
    return publicKey(path.mid(start));
}

inline QString safeMediaStem(QString value) {
    for (int i=0;i<value.size();++i) {
        const ushort c=value.at(i).unicode();
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') ||
              (c>='0' && c<='9') || c=='_' || c=='-'))
            value[i]=QLatin1Char('_');
    }
    return value;
}
}
#endif
