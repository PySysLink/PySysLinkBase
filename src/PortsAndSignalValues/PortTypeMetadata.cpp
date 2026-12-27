#include "PortTypeMetadata.h"
#include <sstream>

namespace PySysLinkBase
{

std::string PortCategoryToString(PortCategory cat)
{
    switch (cat)
    {
        case PortCategory::FullySupportedSignalValue: return "FullySupportedSignalValue";
        case PortCategory::Enumeration: return "Enumeration";
        case PortCategory::Structure: return "Structure";
        case PortCategory::PointerToObject: return "PointerToObject";
        case PortCategory::OtherType: return "OtherType";
        case PortCategory::Inherited: return "Inherited";
        case PortCategory::Unknown: return "Unknown";
        default: return "Invalid";
    }
}

static bool starts_with(const std::string& s, const std::string& prefix)
{
    return s.rfind(prefix, 0) == 0;
}

std::vector<PortTypeMetadata> ParsePortTypeMetadatas(const std::vector<std::string>& portTypeStrs)
{
    std::vector<PortTypeMetadata> portTypes;

    for (const auto& str : portTypeStrs)
    {
        PortTypeMetadata meta;

        // -------------------------------
        // FullySupportedSignalValue
        // -------------------------------
        if (starts_with(str, "FullySupportedSignalValue."))
        {
            meta.category = PortCategory::FullySupportedSignalValue;
            meta.signalValueType = str.substr(std::string("FullySupportedSignalValue.").size());
        }
        else if (str == "FullySupportedSignalValueType.Any")
        {
            meta.category = PortCategory::FullySupportedSignalValue;
            meta.signalValueType = std::nullopt;
        }

        // -------------------------------
        // Enumeration
        // -------------------------------
        else if (starts_with(str, "Enumeration:"))
        {
            meta.category = PortCategory::Enumeration;
            meta.enumerationName = str.substr(std::string("Enumeration:").size());
        }

        // -------------------------------
        // Structure
        // -------------------------------
        else if (starts_with(str, "Structure:"))
        {
            meta.category = PortCategory::Structure;
            meta.structureName = str.substr(std::string("Structure:").size());
        }

        // -------------------------------
        // PointerToObject
        // -------------------------------
        else if (starts_with(str, "PointerToObject:"))
        {
            meta.category = PortCategory::PointerToObject;
            meta.pointingObjectClassName = str.substr(std::string("PointerToObject:").size());
        }

        // -------------------------------
        // OtherType
        // -------------------------------
        else if (starts_with(str, "OtherType:"))
        {
            meta.category = PortCategory::OtherType;
            meta.otherTypeName = str.substr(std::string("OtherType:").size());
        }

        // -------------------------------
        // Inherited
        // -------------------------------
        else if (starts_with(str, "Inherited"))
        {
            meta.category = PortCategory::Inherited;

            // Optional: parse group or supported types later
            // For now, just mark it as inherited
        }

        else
        {
            throw std::invalid_argument("Unsupported port type string: " + str);
        }

        portTypes.push_back(meta);
    }

    return portTypes;
}

}