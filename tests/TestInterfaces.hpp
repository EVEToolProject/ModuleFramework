#pragma once

class ITestExport
{
public:
    static constexpr const char* id = "ITestExport";
    virtual ~ITestExport() = default;
    virtual int value() const noexcept = 0;
};

class ISecondTestExport
{
public:
    static constexpr const char* id = "ISecondTestExport";
    virtual ~ISecondTestExport() = default;
    virtual int otherValue() const noexcept = 0;
};
