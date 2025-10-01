#pragma once

#include <QtWidgets/QMainWindow>
#include "ui_MinecraftToolsGUI.h"
#include <QtNetwork/QTcpSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <chrono>
#include <iostream>
using namespace std;

class MinecraftToolsGUI : public QMainWindow
{
    Q_OBJECT

public:
    MinecraftToolsGUI(QWidget *parent = nullptr);
    ~MinecraftToolsGUI();

private:
    Ui::MinecraftToolsGUIClass ui;
    QTcpSocket* socket = nullptr;
    QByteArray responseBuffer;

public slots:
    void onGetMotdClicked();
    void onSocketConnected();
    void onSocketReadyRead();
    void onSocketError(QAbstractSocket::SocketError socketError);
};

