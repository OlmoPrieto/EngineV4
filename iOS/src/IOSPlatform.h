#pragma once

namespace alchemistra
{
  namespace ios
  {
    using InitCallback = bool (*)();
    using StepCallback = bool (*)();
    using ShutdownCallback = void (*)();

    int RunIOSApplication(int iArgc, char **ppArgv, InitCallback pfncInit, StepCallback pfncStep,
                          ShutdownCallback pfncShutdown);
  } // namespace ios
} // namespace alchemistra
