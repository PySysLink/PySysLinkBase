#include "Port.h"
#include <typeinfo>
#include <stdexcept>

namespace PySysLinkBase
{
    Port::Port(std::shared_ptr<UnknownTypeSignalValue> value) : 
        value(value)
    {
    }


    void Port::TryCopyValueToPort(Port &otherPort) const
    {
        const UnknownTypeSignalValue& newValue = this->GetValueReference();
        const UnknownTypeSignalValue& otherValue = otherPort.GetValueReference();
        if (typeid(newValue) == typeid(otherValue))
        {
            otherPort.SetValue(newValue.clone());
        }
        else
        {
            throw std::bad_cast();
        }
    } 

    void Port::SetValue(std::shared_ptr<UnknownTypeSignalValue> value)
    {
        this->value = value;
    }
    std::shared_ptr<UnknownTypeSignalValue> Port::GetValue() const
    {
        return this->GetValueReference().clone();
    }

    const UnknownTypeSignalValue& Port::GetValueReference() const
    {
        if (!this->value)
        {
            throw std::runtime_error("Value was null, should not be");
        }
        return *this->value;
    }
} // namespace PySysLinkBase
