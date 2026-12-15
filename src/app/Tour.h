#pragma once

#include <QString>

class BackendContext;
class MainWindow;

// Developer tool: visits every page with real results and saves a picture of
// each into a folder. Started with --tour <folder>; nothing in it is staged
// except the hosts and targets it uses. It runs no speed test.
void runTour(MainWindow &window, BackendContext &backend, const QString &folder, const QString &captureFile);
