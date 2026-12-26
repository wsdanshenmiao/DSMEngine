#include "Component/NativeScript.h"

namespace DSM
{
    void NativeScript::Attach(bool enabled)
    {
        m_Enabled = enabled;
        m_Started = false;
        m_Destroyed = false;
        OnAwake();
        if (m_Enabled) {
            OnEnable();
        }
    }

    void NativeScript::Tick(float deltaTime)
    {
        if (!m_Enabled || m_Destroyed) {
            return;
        }
        if (!m_Started) {
            m_Started = true;
            OnStart();
        }
        if (m_Enabled && !m_Destroyed) {
            OnUpdate(deltaTime);
        }
    }

    void NativeScript::DrawGui()
    {
        if (m_Enabled && !m_Destroyed) {
            OnGUI();
        }
    }

    void NativeScript::SetEnabledInternal(bool enabled)
    {
        if (m_Destroyed || m_Enabled == enabled) {
            return;
        }
        m_Enabled = enabled;
        if (enabled) {
            OnEnable();
        }
        else {
            OnDisable();
        }
    }

    void NativeScript::Destroy()
    {
        if (m_Destroyed) {
            return;
        }
        if (m_Enabled) {
            m_Enabled = false;
            OnDisable();
        }
        OnDestroy();
        m_Destroyed = true;
    }
}
