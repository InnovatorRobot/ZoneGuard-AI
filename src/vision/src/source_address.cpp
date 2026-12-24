#include "vision/source_address.h"

#include <QCryptographicHash>
#include <QRegularExpression>

namespace ZoneGuardAI
{
namespace Vision
{
namespace
{
QString const kHiddenLogin{QStringLiteral("***@")};
QString const kHiddenParameters{QStringLiteral("...")};

/** Index just after "scheme://", or -1 when the source is not an address. */
int addressStart(QString const& source)
{
    int const separator{static_cast<int>(source.indexOf(QStringLiteral("://")))};
    if (separator <= 0 || source.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive))
    {
        return -1;
    }
    return separator + 3;
}
}  // namespace

QString hideSecrets(QString const& source)
{
    int const start{addressStart(source)};
    if (start < 0)
    {
        return source;
    }

    QString const scheme{source.left(start)};
    QString rest{source.mid(start)};
    QString login{};
    // Passwords may contain '@' or '/', so search for the last '@'.
    int const at{static_cast<int>(rest.lastIndexOf(QLatin1Char('@')))};
    if (at >= 0)
    {
        login = kHiddenLogin;
        rest  = rest.mid(at + 1);
    }
    int const parameters{
        static_cast<int>(rest.indexOf(QRegularExpression(QStringLiteral("[?=;#]"))))};
    if (parameters >= 0)
    {
        rest = rest.left(parameters + 1) + kHiddenParameters;
    }
    return scheme + login + rest;
}

bool hasHiddenSecrets(QString const& source)
{
    int const start{addressStart(source)};
    return start >= 0 && (source.mid(start).startsWith(kHiddenLogin) ||
                          source.endsWith(kHiddenParameters));
}

QString sourceKey(QString const& source)
{
    int const start{addressStart(source)};
    if (start < 0)
    {
        return source;
    }

    QString address{source};
    int const at{static_cast<int>(address.lastIndexOf(QLatin1Char('@')))};
    if (at >= start)
    {
        address.remove(start, at + 1 - start);
    }
    static QRegularExpression const kSecretValue{
        QStringLiteral("((?:pas|pwd|token|secret|key|auth)[^=&/]*=)[^&/]*"),
        QRegularExpression::CaseInsensitiveOption};
    address.replace(kSecretValue, QStringLiteral("\\1"));

    if (hideSecrets(address) == address)
    {
        return address;
    }
    // Other parameters tell channels apart, but could still be private.
    return QStringLiteral("sha256:") +
           QString::fromLatin1(
               QCryptographicHash::hash(address.toUtf8(), QCryptographicHash::Sha256).toHex());
}

}  // namespace Vision
}  // namespace ZoneGuardAI
