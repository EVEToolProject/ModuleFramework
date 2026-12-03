#pragma once

#include <vector>

class ISecondTestExport;

class ITestExport
{
public:
    static constexpr const char* id = "ITestExport";
    virtual ~ITestExport() = default;
    virtual int value() const noexcept = 0;
    virtual ::ISecondTestExport* child() noexcept = 0;
    virtual ::ISecondTestExport& childReference() noexcept = 0;
    virtual const std::vector<::ISecondTestExport*>& children() noexcept = 0;
};

class ISecondTestExport
{
public:
    static constexpr const char* id = "ISecondTestExport";
    virtual ~ISecondTestExport() = default;
    virtual int otherValue() const noexcept = 0;
};
