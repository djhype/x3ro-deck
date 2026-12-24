// SPDX-FileCopyrightText: 2026 x3ro
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStringList>
#include <QtTest>

// Answers /containers/json with `containers` and holds /events open.
class FakeEngine : public QObject
{
public:
    FakeEngine(const QString &path, const QJsonArray &containers)
        : m_containers(containers)
    {
        QLocalServer::removeServer(path);
        QVERIFY(m_server.listen(path));
        connect(&m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *s = m_server.nextPendingConnection()) {
                connect(s, &QLocalSocket::readyRead, s, [this, s] {
                    const QByteArray req = s->readAll();
                    requests.append(QString::fromUtf8(req.left(req.indexOf('\r'))));
                    if (req.startsWith("GET /events")) {
                        s->write("HTTP/1.0 200 OK\r\nContent-Type: application/json\r\n\r\n");
                        return;
                    }
                    const QByteArray body
                        = req.startsWith("GET /containers/json") ? QJsonDocument(m_containers).toJson() : QByteArray("{}");
                    s->write("HTTP/1.0 200 OK\r\nContent-Type: application/json\r\n\r\n" + body);
                    s->disconnectFromServer();
                });
            }
        });
    }
    QStringList requests;

private:
    QLocalServer m_server;
    QJsonArray m_containers;
};
