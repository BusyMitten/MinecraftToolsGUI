#include "MinecraftToolsGUI.h"
#include <QtWidgets/QApplication>

int main(int argc, char *argv[])
{
    cout << "hello, world" << endl;
    QApplication app(argc, argv);
    MinecraftToolsGUI window;
    window.show();
    return app.exec();
}
