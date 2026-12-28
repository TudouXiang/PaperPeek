#pragma once
#include "check.hpp"
#include <windows.h>
#include <string>

// Keep precisely the new test child on the private desktop in our job. This
// closes it even if the test runner times out during startup. Let unrelated
// descendants (Office's shared services, for example) run outside the job.
class DesktopChild {
public:
    PROCESS_INFORMATION info{};
    DesktopChild()=default;
    DesktopChild(const DesktopChild&)=delete;
    DesktopChild& operator=(const DesktopChild&)=delete;
    ~DesktopChild() {
        if(job_) CloseHandle(job_);
        if(info.hProcess) CloseHandle(info.hProcess);
        if(info.hThread) CloseHandle(info.hThread);
    }
    void start(const wchar_t* executable,std::wstring arguments,std::wstring& desktop) {
        CHECK(!job_ && !desktop.empty());
        job_=CreateJobObjectW(nullptr,nullptr);
        CHECK(job_);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                               JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
        CHECK(SetInformationJobObject(job_,JobObjectExtendedLimitInformation,&limits,sizeof(limits)));
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        startup.lpDesktop=desktop.data();
        CHECK(CreateProcessW(executable,arguments.data(),nullptr,nullptr,FALSE,
                             CREATE_SUSPENDED,nullptr,nullptr,&startup,&info));
        if(!AssignProcessToJobObject(job_,info.hProcess)) {
            TerminateProcess(info.hProcess,99); // never resumed
            throw std::runtime_error("Cannot isolate the test process");
        }
        CHECK(ResumeThread(info.hThread)!=DWORD(-1));
    }
private:
    HANDLE job_{};
};
