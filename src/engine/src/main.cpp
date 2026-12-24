#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include <unistd.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QMetaObject>
#include <QMetaType>
#include <opencv2/opencv.hpp>

#include "engine/engine.h"

namespace
{
bool writeAll(int file, QByteArray const& data)
{
    qint64 sent{0};
    while (sent < data.size())
    {
        ssize_t const count{
            ::write(file, data.constData() + sent, static_cast<std::size_t>(data.size() - sent))};
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            return false;
        }
        sent += count;
    }
    return true;
}
}  // namespace

/**
 * Commands come in on standard input, one JSON object per line, and messages go
 * out on standard output (see docs/engine-protocol.md). It ends when the input
 * is closed, so it never keeps running after the app that started it.
 */
int main(int argc, char* argv[])
{
    std::signal(SIGPIPE, SIG_IGN);

    // Libraries may print to standard output, which would break the messages.
    int const output{::dup(STDOUT_FILENO)};
    if (output < 0 || ::dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
    {
        return EXIT_FAILURE;
    }

    QCoreApplication app(argc, argv);
    qRegisterMetaType<cv::Mat>("cv::Mat");
    // The name selects the folder of the settings, shared with the Qt app.
    QCoreApplication::setApplicationName(QStringLiteral("ZoneGuard-AI"));

    ZoneGuardAI::Engine::Engine engine{
        [output](QByteArray const& data) { return writeAll(output, data); },
        qEnvironmentVariable("ZONEGUARD_MODELS_DIR", QStringLiteral(ZONEGUARD_MODELS_DIR)),
        qEnvironmentVariable("ZONEGUARD_SETTINGS")};

    std::thread reader{[&engine, &app] {
        std::string line{};
        while (std::getline(std::cin, line))
        {
            QByteArray const command{QByteArray::fromStdString(line)};
            QMetaObject::invokeMethod(
                &engine, [&engine, command] { engine.handle(command); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(&app, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
    }};

    int const result{QCoreApplication::exec()};
    reader.join();
    return result;
}
