#include "MinecraftToolsGUI.h"
#include <QTcpSocket>
#include <QUdpSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QJsonArray>
#include <QtConcurrent>
#include <QFuture>
#include <QMetaObject>

// VarInt 编码函数
QByteArray writeVarInt(int value) {
    QByteArray out;
    do {
        quint8 temp = value & 0x7F;
        value >>= 7;
        if (value != 0) temp |= 0x80;
        out.append(temp);
    } while (value != 0);
    return out;
}

// 递归提取 description 字段所有 text
QString extractText(const QJsonValue& val) {
    QString result;
    if (val.isString()) {
        result += val.toString();
    } else if (val.isObject()) {
        QJsonObject obj = val.toObject();
        if (obj.contains("text")) result += obj["text"].toString();
        if (obj.contains("extra") && obj["extra"].isArray()) {
            QJsonArray arr = obj["extra"].toArray();
            for (int i = 0; i < arr.size(); ++i) {
                result += extractText(arr.at(i));
            }
        }
    }
    return result;
}

// 颜色安全映射函数，避免黑色/白色在深浅背景下不可见
QString getSafeColor(const QString& color) {
    if (color == "black") return "#444444"; // 深灰
    if (color == "white") return "#DDDDDD"; // 浅灰
    return color;
}

// 递归提取 description 字段所有 text 并生成 HTML（支持 color）
QString extractTextHtml(const QJsonValue& val) {
    QString result;
    if (val.isString()) {
        result += val.toString();
    } else if (val.isObject()) {
        QJsonObject obj = val.toObject();
        QString color;
        if (obj.contains("color")) color = obj["color"].toString();
        QString text = obj.contains("text") ? obj["text"].toString() : "";
        QString htmlText = text;
        if (!color.isEmpty()) {
            htmlText = QString("<span style=\"color:%1;\">%2</span>").arg(getSafeColor(color), text);
        }
        result += htmlText;
        if (obj.contains("extra") && obj["extra"].isArray()) {
            QJsonArray arr = obj["extra"].toArray();
            for (int i = 0; i < arr.size(); ++i) {
                result += extractTextHtml(arr.at(i));
            }
        }
    }
    // 替换换行符为 <br>
    result.replace("\n", "<br>");
    return result;
}

// 解析 § 颜色代码为 HTML
QString parseSectionColorCodes(const QString& input) {
    static const QMap<QChar, QString> colorMap = {
        {'0', "#000000"}, {'1', "#0000AA"}, {'2', "#00AA00"}, {'3', "#00AAAA"},
        {'4', "#AA0000"}, {'5', "#AA00AA"}, {'6', "#FFAA00"}, {'7', "#AAAAAA"},
        {'8', "#555555"}, {'9', "#5555FF"}, {'a', "#55FF55"}, {'b', "#55FFFF"},
        {'c', "#FF5555"}, {'d', "#FF55FF"}, {'e', "#FFFF55"}, {'f', "#FFFFFF"}
    };
    static const QMap<QChar, QString> styleMap = {
        {'l', "font-weight:bold;"},
        {'m', "text-decoration:line-through;"},
        {'n', "text-decoration:underline;"},
        {'o', "font-style:italic;"}
    };
    QString html;
    QString currColor;
    QSet<QChar> currFormats;
    bool openSpan = false;

    auto getStyle = [&]() {
        QString style;
        if (!currColor.isEmpty()) style += "color:" + currColor + ";";
        for (QChar f : currFormats) style += styleMap.value(f, "");
        return style;
    };
    auto open = [&]() {
        html += "<span style=\"" + getStyle() + "\">";
        openSpan = true;
    };
    auto close = [&]() {
        if (openSpan) html += "</span>";
        openSpan = false;
    };

    for (int i = 0; i < input.length(); ++i) {
        if (input[i] == QChar(0x00A7) && i + 1 < input.length()) {
            QChar code = input[i + 1].toLower();
            i++;
            if (colorMap.contains(code)) {
                close();
                currColor = colorMap[code];
                // 颜色代码后格式不变
                open();
            } else if (styleMap.contains(code)) {
                close();
                currFormats.insert(code);
                open();
            } else if (code == 'r') {
                close();
                currColor.clear();
                currFormats.clear();
            }
        } else if (input[i] == '\n') {
            html += "<br>";
        } else {
            if (!openSpan) open();
            html += input[i];
        }
    }
    close();
    return html;
}

// 获取延迟对应的颜色
QString getPingColor(int ping) {
    if (ping <= 50) return "#55FF55"; // 绿
    if (ping <= 100) return "#FFFF55"; // 黄
    if (ping <= 200) return "#FFAA00"; // 橙
    return "#FF5555"; // 红
}

MinecraftToolsGUI::MinecraftToolsGUI(QWidget *parent)
    : QMainWindow(parent)
{
    ui.setupUi(this);
    // 添加协议选择项
    ui.protoolCombo->addItem("Minecraft: Java");
    ui.protoolCombo->addItem("Minecraft: Bedrock");
    ui.protoolCombo->setCurrentIndex(0);
    // 添加常用版本号
    ui.versionCombo->addItem("1.20.4");
    ui.versionCombo->addItem("1.19.4");
    ui.versionCombo->addItem("1.18.2");
    ui.versionCombo->addItem("1.16.5");
    ui.versionCombo->addItem("1.12.2");
    ui.versionCombo->addItem("1.8.9");
    ui.versionCombo->setCurrentText("1.12.2");
    connect(ui.getMotd, &QPushButton::clicked, this, &MinecraftToolsGUI::onGetMotdClicked);
}

MinecraftToolsGUI::~MinecraftToolsGUI()
 {}

void MinecraftToolsGUI::onGetMotdClicked()
{
    QString ip = ui.ipInput->text().isEmpty()?ui.ipInput->placeholderText(): ui.ipInput->text();
    int port = ui.portInput->text().isEmpty()?ui.portInput->placeholderText().toInt() : ui.portInput->text().toInt();
    int time = ui.timeInput->text().isEmpty() ? ui.timeInput->placeholderText().toInt() *  1000 : ui.timeInput->text().toInt() * 1000;
    QString protocol = ui.protoolCombo->currentText();
    // 版本号与协议号映射
    QMap<QString, int> versionMap = {
        {"1.20.4", 765},
        {"1.19.4", 762},
        {"1.18.2", 757},
        {"1.16.5", 754},
        {"1.12.2", 340},
        {"1.8.9", 47}
    };
    QString version = ui.versionCombo->currentText();
    int protocolVersion = versionMap.value(version, 340); // 默认340
    if (protocol == "Minecraft: Java") {
        // Java 逻辑
        QtConcurrent::run([=]() {
            QTcpSocket socket;
            socket.connectToHost(ip, port);
            if (!socket.waitForConnected(time)) {
                QString timeStr = QDateTime::currentDateTime().toString("yyyy/MM/dd HH:mm:ss");
                QString msg = QString("[%1] 连接服务器失败: %2").arg(timeStr, socket.errorString());
                QMetaObject::invokeMethod(ui.motdOutput, "setText", Qt::QueuedConnection, Q_ARG(QString, msg));
                return;
            }

            QByteArray handshake;
            handshake += writeVarInt(0x00); // packet id: handshake
            handshake += writeVarInt(protocolVersion);  // 协议版本
            handshake += writeVarInt(ip.length());
            handshake += ip.toUtf8();
            handshake += QByteArray::fromRawData(reinterpret_cast<const char*>(&port), 2);
            handshake += writeVarInt(0x01); // intention: status

            QByteArray handshakePacket;
            handshakePacket += writeVarInt(handshake.length());
            handshakePacket += handshake;

            socket.write(handshakePacket);
            socket.flush();

            QByteArray statusRequest;
            statusRequest += writeVarInt(0x01); // length
            statusRequest += writeVarInt(0x00); // packet id: status request
            socket.write(statusRequest);
            socket.flush();

            if (!socket.waitForReadyRead(time)) {
                QString timeStr = QDateTime::currentDateTime().toString("yyyy/MM/dd HH:mm:ss");
                QString msg = QString("[%1] 服务器无响应").arg(timeStr);
                QMetaObject::invokeMethod(ui.motdOutput, "setText", Qt::QueuedConnection, Q_ARG(QString, msg));
                socket.disconnectFromHost();
                return;
            }
            QByteArray response;
            while (socket.bytesAvailable() > 0 || socket.waitForReadyRead(1000)) {
                response += socket.readAll();
            }

            int jsonStart = response.indexOf('{');
            int jsonEnd = response.lastIndexOf('}');
            if (jsonStart == -1 || jsonEnd == -1 || jsonEnd < jsonStart) {
                QMetaObject::invokeMethod(ui.motdOutput, "setText", Qt::QueuedConnection, Q_ARG(QString, "未能解析服务器响应"));
                return;
            }
            QByteArray jsonData = response.mid(jsonStart, jsonEnd - jsonStart + 1);
            QJsonDocument doc = QJsonDocument::fromJson(jsonData);
            if (!doc.isObject()) {
                QMetaObject::invokeMethod(ui.motdOutput, "setText", Qt::QueuedConnection, Q_ARG(QString, "响应不是有效的 JSON"));
                return;
            }
            QJsonObject obj = doc.object();

            QString motdHtml;
            if (obj.contains("description")) {
                // 支持 JSON 结构和纯 § 代码 MOTD
                if (obj["description"].isString()) {
                    motdHtml = parseSectionColorCodes(obj["description"].toString());
                } else {
                    motdHtml = extractTextHtml(obj["description"]);
                }
            } else {
                motdHtml = "未找到 Motd";
            }

            // 解析 favicon 并插入图片
            QString iconHtml;
            if (obj.contains("favicon")) {
                QString favicon = obj["favicon"].toString();
                QString base64 = favicon;
                if (favicon.startsWith("data:image/png;base64,")) {
                    base64 = favicon.mid(QString("data:image/png;base64,").length());
                }
                iconHtml = QString("<img src=\"data:image/png;base64,%1\" style=\"vertical-align:middle;\" />").arg(base64);
            }

            // 发送 ping 包，等待 pong，计算延迟
            qint64 pingTime = QDateTime::currentMSecsSinceEpoch();
            QByteArray pingPacket;
            pingPacket += writeVarInt(0x09); // length: 1 (packet id) + 8 (long)
            pingPacket += writeVarInt(0x01); // packet id: ping
            qint64 payload = pingTime;
            for (int i = 7; i >= 0; --i) {
                pingPacket.append(static_cast<char>((payload >> (i * 8)) & 0xFF));
            }
            socket.write(pingPacket);
            socket.flush();

            int ping = -1;
            if (socket.waitForReadyRead(3000)) {
                QByteArray pongResp = socket.readAll();
                // 查找 pong 包的 payload
                int idx = pongResp.indexOf((char)0x01); // packet id: 0x01
                if (idx != -1 && pongResp.size() >= idx + 9) {
                    qint64 pongPayload = 0;
                    for (int i = 0; i < 8; ++i) {
                        pongPayload = (pongPayload << 8) | (static_cast<unsigned char>(pongResp[idx + 1 + i]));
                    }
                    ping = static_cast<int>(QDateTime::currentMSecsSinceEpoch() - pongPayload);
                }
            }

            QString pingHtml;
            if (ping >= 0) {
                pingHtml = QString(
                    "<span style='color:%1;font-size:18px;font-weight:bold;'>Ping: %2ms</span>"
                ).arg(getPingColor(ping)).arg(ping);
            } else {
                pingHtml = "<span style='color:#FF5555;font-size:18px;font-weight:bold;'>Ping: 超时</span>";
            }

            QString html = QString(
                "<table style='width:100%%;'><tr>"
                "<td style='vertical-align:top;'>%1<br>%2</td>"
                "<td style='text-align:right;vertical-align:top;'>%3</td>"
                "</tr></table>"
            ).arg(iconHtml, motdHtml, pingHtml);
            QMetaObject::invokeMethod(ui.motdOutput, "setHtml", Qt::QueuedConnection, Q_ARG(QString, html));
            socket.disconnectFromHost();
        });
    } else {
        // Bedrock 逻辑
        QtConcurrent::run([=]() {
            QUdpSocket udp;
            QByteArray pingPacket;
            // 构造 Bedrock ping 包
            pingPacket.append('\x01');
            pingPacket.append(QByteArray(7, '\0'));
            pingPacket.append('\x00');
            pingPacket.append(QByteArray::fromHex("ffff00fefefefefefdfdfdfd12345678"));
            // 16字节clientGUID（随便填）
            pingPacket.append(QByteArray::fromHex("11223344556677889900aabbccddeeff"));
            udp.writeDatagram(pingPacket, QHostAddress(ip), port);
            qint64 sendTime = QDateTime::currentMSecsSinceEpoch();
            if (!udp.waitForReadyRead(time)) {
                QString msg = QString("[%1] 服务器无响应").arg(QDateTime::currentDateTime().toString("yyyy/MM/dd HH:mm:ss"));
                QMetaObject::invokeMethod(ui.motdOutput, "setText", Qt::QueuedConnection, Q_ARG(QString, msg));
                return;
            }
            QByteArray resp;
            while (udp.hasPendingDatagrams()) {
                resp.resize(udp.pendingDatagramSize());
                udp.readDatagram(resp.data(), resp.size());
            }
            qint64 ping = QDateTime::currentMSecsSinceEpoch() - sendTime;
            // 解析 motd
            int idx = resp.indexOf(QByteArray::fromHex("00ffff00fefefefefefdfdfdfd12345678"));
            QString motdHtml = "";
            if (idx != -1) {
                QList<QByteArray> fields = resp.mid(idx + 16).split(';');
                if (fields.size() > 1) {
                    motdHtml = fields[1]; // 服务器名
                    motdHtml.replace("\u00A7", "§");
                    motdHtml = parseSectionColorCodes(motdHtml);
                }
            } else {
                motdHtml = "未能解析服务器响应";
            }
            QString pingHtml = QString("<span style='color:%1;font-size:18px;font-weight:bold;'>Ping: %2ms</span>")
                .arg(getPingColor((int)ping)).arg(ping);
            QString html = QString(
                "<table style='width:100%%;'><tr>"
                "<td style='vertical-align:top;'>%1</td>"
                "<td style='text-align:right;vertical-align:top;'>%2</td>"
                "</tr></table>"
            ).arg(motdHtml, pingHtml);
            QMetaObject::invokeMethod(ui.motdOutput, "setHtml", Qt::QueuedConnection, Q_ARG(QString, html));
        });
    }
}

void MinecraftToolsGUI::onSocketConnected()
{
    // 连接成功时的处理逻辑
}

void MinecraftToolsGUI::onSocketReadyRead()
{
    // 有数据可读时的处理逻辑
}

void MinecraftToolsGUI::onSocketError(QAbstractSocket::SocketError socketError)
{
    // 错误处理逻辑
}

