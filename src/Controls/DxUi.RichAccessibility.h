#pragma once
// Private implementation included inside DxUi.Accessibility.cpp's anonymous
// namespace, after the common provider/identity helpers. Semantic fragments use
// the existing host snapshot and dispatch; they own no control, HWND or worker.

[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> GuardedElementSnapshot(WindowHostAccessibilityTarget*,
                                                                                  HWND,
                                                                                  const std::shared_ptr<const AccessibilitySnapshot>&,
                                                                                  const ControlPath*,
                                                                                  const AccessibilityControlIdentity&) noexcept;
HRESULT DispatchAccessibilityUiActionToWindowThread(HWND, AccessibilityUiActionRequest&) noexcept;
[[nodiscard]] std::optional<uint64_t> BeginRichSemanticStateChange(
    WindowHostAccessibilityTarget&, const AccessibilityControlNavigationSnapshot&, size_t, uint64_t, PROPERTYID, LONG, LONG) noexcept;
void CompleteRichSemanticStateChange(WindowHostAccessibilityTarget&, uint64_t, bool) noexcept;

[[nodiscard]] std::optional<D2D1_RECT_F> SemanticFragmentBounds(const AccessibilitySnapshot& snapshot,
                                                                const AccessibilityControlNavigationSnapshot& record,
                                                                size_t element) noexcept
{
    // W5.3: stored in the editor's own coordinates, resolved to where they are shown (the editor's render effects and scrolls).
    const auto& stored = record.Text().controlRichText->bounds[element];
    auto bounds        = stored ? ResolveInControlScope(FindSnapshotControlScope(snapshot, record.path), *stored) : std::nullopt;
    const auto clip    = FindSnapshotFragmentBounds(snapshot, AccessibilityFragmentKind::Control, record.path, 0u, 0u, 0u);
    if (! bounds || ! clip)
        return std::nullopt;
    bounds->left   = std::max(bounds->left, clip->left);
    bounds->top    = std::max(bounds->top, clip->top);
    bounds->right  = std::min(bounds->right, clip->right);
    bounds->bottom = std::min(bounds->bottom, clip->bottom);
    return bounds->left < bounds->right && bounds->top < bounds->bottom ? bounds : std::nullopt;
}

[[nodiscard]] size_t EnclosingSemanticElement(const RichText::SemanticDocument& document, TextRangeSpan range) noexcept
{
    const auto elements = document.Elements();
    if (range.start == 0u && range.end == document.Map().SourceLength())
        return 0u; // DocumentRange always encloses the text provider itself.
    size_t enclosing = 0u;
    std::optional<RichText::MarkdownRange> displayEnvelope;
    if (! document.Navigation().empty())
    {
        // A moved definition can overlap its former source container's raw
        // envelope while being a different display/root child. Inspect source
        // owners once, without allocations or a spans-by-elements nested walk.
        for (const auto& span : document.Map().Spans())
        {
            const auto first = std::max(range.start, span.source.first), last = std::min(range.end, span.source.last);
            if (! span.primary || first >= last)
                continue;
            const bool linear = span.kind == RichText::DisplaySpanKind::Source;
            const RichText::MarkdownRange display{linear ? span.display.first + first - span.source.first : span.display.first,
                                                  linear ? span.display.first + last - span.source.first : span.display.last};
            if (! displayEnvelope)
                displayEnvelope = display;
            else
            {
                displayEnvelope->first = std::min(displayEnvelope->first, display.first);
                displayEnvelope->last  = std::max(displayEnvelope->last, display.last);
            }
        }
        for (size_t index = 1u; index < elements.size(); ++index)
        {
            const auto& element = elements[index];
            if (element.role == RichText::SemanticRole::Footnote && element.source.first <= range.start && element.source.last >= range.end &&
                (range.start != range.end || range.start < element.source.last))
            {
                enclosing = index; // Includes hidden definition labels and blank source positions.
                break;
            }
        }
    }
    for (size_t index = 1u; index < elements.size(); ++index)
    {
        const auto& element = elements[index];
        if (element.role == RichText::SemanticRole::FootnoteBacklink ||
            (element.role == RichText::SemanticRole::Paragraph && element.source.first == element.source.last))
            continue; // Generated navigation does not enclose another raw range.
        if (element.source.first > range.start || element.source.last < range.end ||
            (range.start == range.end && range.start == element.source.last && element.source.first != element.source.last))
            continue;
        if (displayEnvelope && (element.display.first > displayEnvelope->first || element.display.last < displayEnvelope->last))
            continue;
        // Depth-first semantic order gives the innermost descendant, without
        // allowing an unrelated padded sibling at the same ACP to replace it.
        size_t parent = element.parent;
        while (parent != RichText::MarkdownNoNode && parent != enclosing)
            parent = elements[parent].parent;
        if (parent == enclosing)
            enclosing = index;
    }
    return enclosing;
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RichSemanticElementProvider final : public IRawElementProviderSimple,
                                          public IRawElementProviderFragment,
                                          public IInvokeProvider,
                                          public IExpandCollapseProvider,
                                          public IToggleProvider,
                                          public IGridProvider,
                                          public ITableProvider,
                                          public IGridItemProvider,
                                          public ITableItemProvider
{
    Failure::ObjectLifetime _failureLifetime;

public:
    RichSemanticElementProvider(
        WindowHostAccessibilityTarget* target, HWND hwnd, const AccessibilityControlNavigationSnapshot& record, size_t element, bool codeCopy) noexcept
        : _target(target),
          _hwnd(hwnd),
          _path(record.path),
          _identity(CaptureControlIdentity(record)),
          _document(record.RichSemantic()),
          _publication(record.RichSemantic()->Identity()),
          _semanticRevision(record.RichSemanticRevision()),
          _element(element),
          _codeCopy(codeCopy)
    {
        static_cast<void>(_target->AddRef());
    }
    static wil::com_ptr_nothrow<IRawElementProviderSimple> Create(WindowHostAccessibilityTarget* target,
                                                                  HWND hwnd,
                                                                  const AccessibilityControlNavigationSnapshot& record,
                                                                  size_t element,
                                                                  bool codeCopy    = false,
                                                                  HRESULT* failure = nullptr) noexcept
    {
        const Failure::Scope outerFailureScope;
        wil::com_ptr_nothrow<IRawElementProviderSimple> result;
        if (failure)
            *failure = UIA_E_ELEMENTNOTAVAILABLE;
        HoldAccessibilityPeerCreationForTest(hwnd);
        if (! target || ! record.HasCurrentRichSemantic() || element == 0u || element >= record.RichSemantic()->Elements().size() ||
            (codeCopy && (element >= record.Text().controlRichText->copyBounds.size() || ! record.Text().controlRichText->copyBounds[element])))
            return result;
        if (failure)
            *failure = E_OUTOFMEMORY;
        auto* provider = new (std::nothrow) RichSemanticElementProvider(target, hwnd, record, element, codeCopy);
        if (provider)
        {
            result.attach(provider);
            if (! provider->CaptureSnapshot())
            {
                if (failure)
                    *failure = UIA_E_ELEMENTNOTAVAILABLE;
                result.reset();
            }
            else if (failure)
                *failure = S_OK;
        }
        return result;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple))
            *result = static_cast<IRawElementProviderSimple*>(this);
        else if (id == __uuidof(IRawElementProviderFragment))
            *result = static_cast<IRawElementProviderFragment*>(this);
        else if (id == __uuidof(IInvokeProvider))
            *result = static_cast<IInvokeProvider*>(this);
        else if (id == __uuidof(IExpandCollapseProvider))
            *result = static_cast<IExpandCollapseProvider*>(this);
        else if (id == __uuidof(IToggleProvider))
            *result = static_cast<IToggleProvider*>(this);
        else if (id == __uuidof(IGridProvider))
            *result = static_cast<IGridProvider*>(this);
        else if (id == __uuidof(ITableProvider))
            *result = static_cast<ITableProvider*>(this);
        else if (id == __uuidof(IGridItemProvider))
            *result = static_cast<IGridItemProvider*>(this);
        else if (id == __uuidof(ITableItemProvider))
            *result = static_cast<ITableItemProvider*>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() noexcept override
    {
        return _references.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }
    ULONG STDMETHODCALLTYPE Release() noexcept override
    {
        const auto remaining = _references.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
        if (! remaining)
        {
            const Failure::Scope retirementScope{std::nothrow};
            static_cast<void>(_target->Release());
            delete this;
        }
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result =
            _target->embedded
                ? static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading | ProviderOptions_ProviderOwnsSetFocus)
                : ProviderOptions_ServerSideProvider;
        return CaptureSnapshot() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result = nullptr;
        return CaptureSnapshot() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& semantic  = record->RichSemantic()->Elements()[_element];
        const auto role       = semantic.role;
        const bool linkAction = role == RichText::SemanticRole::Link && ! record->RichSemantic()->IsSourceEditingElement(_element) &&
                                ((! semantic.wiki && semantic.destination.starts_with(L'#')) || record->Text().controlRichText->externalLinkActivationEnabled);
        const bool inlineSource =
            (role == RichText::SemanticRole::Link || role == RichText::SemanticRole::Image) && record->RichSemantic()->SourceEditingRange(_element).has_value();
        if (id == UIA_InvokePatternId && (_codeCopy || linkAction || record->RichSemantic()->NavigationTarget(_element) ||
                                          (! inlineSource && record->RichSemantic()->SourceEditingRange(_element))))
            *result = static_cast<IInvokeProvider*>(this);
        else if (! _codeCopy && id == UIA_ExpandCollapsePatternId && (inlineSource || role == RichText::SemanticRole::Disclosure))
            *result = static_cast<IExpandCollapseProvider*>(this);
        else if (! _codeCopy && id == UIA_TogglePatternId && role == RichText::SemanticRole::Task)
            *result = static_cast<IToggleProvider*>(this);
        else if (! _codeCopy && id == UIA_GridPatternId && role == RichText::SemanticRole::Table)
            *result = static_cast<IGridProvider*>(this);
        else if (! _codeCopy && id == UIA_TablePatternId && role == RichText::SemanticRole::Table)
            *result = static_cast<ITableProvider*>(this);
        else if (! _codeCopy && id == UIA_GridItemPatternId && role == RichText::SemanticRole::Cell)
            *result = static_cast<IGridItemProvider*>(this);
        else if (! _codeCopy && id == UIA_TableItemPatternId && role == RichText::SemanticRole::Cell)
            *result = static_cast<ITableItemProvider*>(this);
        if (*result)
            AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        VariantInit(result);
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& document = *record->RichSemantic();
        const auto& element  = document.Elements()[_element];
        using enum RichText::SemanticRole;
        if (_codeCopy)
        {
            switch (id)
            {
                case UIA_ControlTypePropertyId: *result = VariantFromInt(UIA_ButtonControlTypeId); return S_OK;
                case UIA_NamePropertyId: return SetVariantFromString(result, record->Text().controlRichText->copyName);
                case UIA_AcceleratorKeyPropertyId: return SetVariantFromString(result, L"Ctrl+Shift+C");
                case UIA_IsControlElementPropertyId:
                case UIA_IsContentElementPropertyId: *result = VariantFromBool(true); return S_OK;
                case UIA_IsKeyboardFocusablePropertyId:
                case UIA_HasKeyboardFocusPropertyId: *result = VariantFromBool(false); return S_OK;
                case UIA_IsEnabledPropertyId: *result = VariantFromBool(record->controlEnabled); return S_OK;
                case UIA_IsOffscreenPropertyId: *result = VariantFromBool(! CopyBounds(*snapshot, *record)); return S_OK;
                default: return S_OK;
            }
        }
        switch (id)
        {
            case UIA_ControlTypePropertyId:
            {
                const auto type = element.role == Disclosure                                                                      ? UIA_ButtonControlTypeId
                                  : element.role == Task                                                                          ? UIA_CheckBoxControlTypeId
                                  : element.role == Link || element.role == FootnoteReference || element.role == FootnoteBacklink ? UIA_HyperlinkControlTypeId
                                  : element.role == Image || element.role == Diagram || element.role == Math                      ? UIA_ImageControlTypeId
                                  : element.role == Table                                                                         ? UIA_TableControlTypeId
                                  : element.role == List || element.role == DefinitionList                                        ? UIA_ListControlTypeId
                                  : element.role == ListItem                                                                      ? UIA_ListItemControlTypeId
                                  : element.role == Row                                                                           ? UIA_DataItemControlTypeId
                                  : element.role == Cell && element.tableHeader                                                   ? UIA_HeaderItemControlTypeId
                                  : element.role == Quote || element.role == Callout || element.role == Metadata || element.role == Footnote
                                      ? UIA_GroupControlTypeId
                                  : element.role == Rule ? UIA_SeparatorControlTypeId
                                                         : UIA_TextControlTypeId;
                *result         = VariantFromInt(type);
                return S_OK;
            }
            case UIA_NamePropertyId:
            {
                const auto& named = element.role == Task && element.parent != RichText::MarkdownNoNode ? document.Elements()[element.parent] : element;
                if (! named.name.empty())
                    return SetVariantFromString(result, named.name);
                const RichText::Detail::TextUnits display(document.Map().Display());
                if (named.display.first > named.display.last || named.display.last > display.size())
                    return E_UNEXPECTED;
                const auto length = named.display.last - named.display.first;
                BSTR name         = SysAllocStringLen(nullptr, static_cast<UINT>(length));
                if (! name && length)
                    return E_OUTOFMEMORY;
                for (std::size_t index = 0u; index < length; ++index)
                    name[index] = display[named.display.first + index];
                result->vt      = VT_BSTR;
                result->bstrVal = name;
                return S_OK;
            }
            case UIA_HelpTextPropertyId:
                if (const auto source = document.SourceEditingRange(_element);
                    source && (document.IsSourceEditingElement(_element) || (element.role != Link && element.role != Image)))
                {
                    if (document.IsSourceEditingElement(_element))
                        return SetVariantFromString(
                            result, RichText::AccessibilityLabels::Text(document.AccessibilityLabelSet().get(), RichText::AccessibilityTextId::ExitSource));
                    if (element.title.empty())
                        return SetVariantFromString(
                            result, RichText::AccessibilityLabels::Text(document.AccessibilityLabelSet().get(), RichText::AccessibilityTextId::EnterSource));
                }
                return SetVariantFromString(result, element.title.empty() ? element.destination : element.title);
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId: *result = VariantFromBool(true); return S_OK;
            case UIA_ExpandCollapseExpandCollapseStatePropertyId:
                if (element.role == Disclosure)
                    *result = VariantFromInt(element.disclosureExpanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
                else if ((element.role == Link || element.role == Image) && document.SourceEditingRange(_element))
                    *result = VariantFromInt(document.IsSourceEditingElement(_element) ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
                return S_OK;
            case UIA_IsKeyboardFocusablePropertyId:
            case UIA_HasKeyboardFocusPropertyId: *result = VariantFromBool(false); return S_OK;
            case UIA_IsEnabledPropertyId: *result = VariantFromBool(record->controlEnabled); return S_OK;
            case UIA_IsOffscreenPropertyId: *result = VariantFromBool(! SemanticFragmentBounds(*snapshot, *record, _element)); return S_OK;
            case UIA_HeadingLevelPropertyId:
                *result = VariantFromInt(element.heading ? HeadingLevel1 + static_cast<int>(element.heading - 1u) : HeadingLevel_None);
                return S_OK;
            case UIA_ToggleToggleStatePropertyId:
                if (element.role == Task)
                    *result = VariantFromInt(element.task == RichText::MarkdownTask::Checked ? ToggleState_On : ToggleState_Off);
                return S_OK;
            default: return S_OK;
        }
    }
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto elements = record->RichSemantic()->Elements();
        const auto& element = elements[_element];
        size_t target       = RichText::MarkdownNoNode;
        bool targetCopy     = false;
        const auto hasCopy  = [&](size_t owner)
        { return owner < record->Text().controlRichText->copyBounds.size() && bool(record->Text().controlRichText->copyBounds[owner]); };
        if (_codeCopy)
        {
            if (direction == NavigateDirection_Parent)
                target = _element;
            else if (direction == NavigateDirection_NextSibling)
                target = element.firstChild;
            else if (direction != NavigateDirection_FirstChild && direction != NavigateDirection_LastChild && direction != NavigateDirection_PreviousSibling)
                return E_INVALIDARG;
        }
        else
            switch (direction)
            {
                case NavigateDirection_Parent: target = element.parent; break;
                case NavigateDirection_FirstChild:
                    if (hasCopy(_element))
                    {
                        target     = _element;
                        targetCopy = true;
                    }
                    else
                        target = element.firstChild;
                    break;
                case NavigateDirection_LastChild:
                    for (auto child = element.firstChild; child != RichText::MarkdownNoNode; child = elements[child].nextSibling)
                        target = child;
                    if (target == RichText::MarkdownNoNode && hasCopy(_element))
                    {
                        target     = _element;
                        targetCopy = true;
                    }
                    break;
                case NavigateDirection_NextSibling: target = element.nextSibling; break;
                case NavigateDirection_PreviousSibling:
                    if (element.parent != RichText::MarkdownNoNode)
                    {
                        for (auto child = elements[element.parent].firstChild; child != _element && child != RichText::MarkdownNoNode;
                             child      = elements[child].nextSibling)
                            target = child;
                        if (target == RichText::MarkdownNoNode && hasCopy(element.parent))
                        {
                            target     = element.parent;
                            targetCopy = true;
                        }
                    }
                    break;
                default: return E_INVALIDARG;
            }
        if (target == RichText::MarkdownNoNode && ! _codeCopy && direction == NavigateDirection_NextSibling && element.parent == 0u &&
            ! record->Text().controlRichText->annotations.empty())
        {
            auto peer = CreateFirstAnnotation(_target, _hwnd, *record);
            return peer ? peer.query_to(result) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        }
        if (target == RichText::MarkdownNoNode)
            return S_OK;
        auto peer = target == 0u ? CreateControlElement(_target, _hwnd, _path, _identity) : Create(_target, _hwnd, *record, target, targetCopy);
        return peer ? peer.query_to(result) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result = nullptr;
        if (! CaptureSnapshot())
            return UIA_E_ELEMENTNOTAVAILABLE;
        RuntimeIdValueBuffer values{};
        size_t count = 0u;
        if (! (AppendRuntimeIdValue(values, count, UiaAppendRuntimeId) && AppendRuntimeIdValue(values, count, 1006) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_target->runtimeId)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_target->runtimeId >> 32u)) && AppendControlPathRuntimeIdPrefix(values, count, _path) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_identity.value)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_identity.value >> 32u)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_publication)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_publication >> 32u)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_semanticRevision)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_semanticRevision >> 32u)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_element))))
            return E_INVALIDARG;
        if (_codeCopy && ! AppendRuntimeIdValue(values, count, 1))
            return E_INVALIDARG;
        return BuildRuntimeId(result, std::span(values.data(), count));
    }
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = {};
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (const auto bounds = _codeCopy ? CopyBounds(*snapshot, *record) : SemanticFragmentBounds(*snapshot, *record, _element))
        {
            if (snapshot->embedded)
                *result = EmbeddedScreenBounds(*snapshot, *bounds);
            else
            {
                const double scale = 1.0 / snapshot->pixelsToDipScale;
                POINT first{static_cast<LONG>(std::lround(bounds->left * scale)), static_cast<LONG>(std::lround(bounds->top * scale))};
                POINT last{static_cast<LONG>(std::lround(bounds->right * scale)), static_cast<LONG>(std::lround(bounds->bottom * scale))};
                if (ClientToScreen(_hwnd, &first) && ClientToScreen(_hwnd, &last))
                    *result = {static_cast<double>(first.x),
                               static_cast<double>(first.y),
                               static_cast<double>(last.x - first.x),
                               static_cast<double>(last.y - first.y)};
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result = nullptr;
        return CaptureSnapshot() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (_target->embedded)
        {
            if (_target->threadId != GetCurrentThreadId())
                return RPC_E_WRONG_THREAD;
            const auto site = _target->site;
            return site ? site->FragmentRoot(result) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        }
        auto root = AcquireCanonicalRootProvider(_target);
        return root ? root.query_to(result) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE SetFocus() noexcept override
    {
        const Failure::Scope outerFailureScope;
        return CaptureSnapshot() ? static_cast<HRESULT>(UIA_E_NOTSUPPORTED) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT STDMETHODCALLTYPE Toggle() noexcept override
    try
    {
        const Failure::Scope outerFailureScope;
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (GetCurrentThreadId() != (_target->embedded ? _target->threadId : snapshot->windowThreadId))
        {
            if (_target->embedded)
                return RPC_E_WRONG_THREAD;
            AccessibilityUiActionRequest request{.stringValue = std::wstring(0u, L' '), .textRangeBoundsDip = std::vector<D2D1_RECT_F>(0u)};
            request.semanticProvider = this;
            request.kind             = AccessibilityUiActionKind::Toggle;
            return DispatchAccessibilityUiActionToWindowThread(_hwnd, request);
        }
        const auto* record = Record(snapshot);
        if (! record || record->RichSemantic()->Elements()[_element].role != RichText::SemanticRole::Task)
            return UIA_E_NOTSUPPORTED;
        if (! record->controlEnabled)
            return UIA_E_ELEMENTNOTENABLED;
        if (record->controlValueReadOnly && ! record->Text().controlRichText->readOnlyTasksInteractive)
            return UIA_E_INVALIDOPERATION;
        auto* host   = _target->ResolveHost();
        auto* editor = host ? Detail::RichEditorAccessibilityAccess::As(ResolveIdentifiedControlAtPath(host->GetRoot(), _path, _identity)) : nullptr;
        if (! editor || ! IsControlPathVisible(host->GetRoot(), _path))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! IsControlEffectivelyInteractive(host->GetRoot(), editor))
            return UIA_E_ELEMENTNOTENABLED;
        if (editor->IsReadOnly() && editor->GetTaskTogglePolicy() != RichTextTaskTogglePolicy::AlwaysInteractive)
            return UIA_E_INVALIDOPERATION;
        const auto& document                                                         = record->RichSemantic();
        const bool checked                                                           = document->Elements()[_element].task == RichText::MarkdownTask::Checked;
        const wil::com_ptr_nothrow<WindowHostAccessibilityTarget> notificationTarget = _target;
        const auto reservation                                                       = BeginRichSemanticStateChange(*notificationTarget.get(),
                                                                                                                    *record,
                                                                                                                    _element,
                                                                                                                    document->Syntax()->Revision() + 1u,
                                                                                                                    UIA_ToggleToggleStatePropertyId,
                                                                                                                    checked ? ToggleState_On : ToggleState_Off,
                                                                                                                    checked ? ToggleState_Off : ToggleState_On);
        if (! reservation)
            return HRESULT_FROM_WIN32(ERROR_BUSY);
        // Do not touch editor after its committed notification: the owner may be destroyed/rebound.
        const bool applied = editor->ToggleSemanticTask(*host, document, _element);
        CompleteRichSemanticStateChange(*notificationTarget.get(), reservation.value(), applied);
        return applied ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    HRESULT STDMETHODCALLTYPE Invoke() noexcept override
    try
    {
        const Failure::Scope outerFailureScope;
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (GetCurrentThreadId() != (_target->embedded ? _target->threadId : snapshot->windowThreadId))
        {
            if (_target->embedded)
                return RPC_E_WRONG_THREAD;
            AccessibilityUiActionRequest request{.stringValue = std::wstring(0u, L' '), .textRangeBoundsDip = std::vector<D2D1_RECT_F>(0u)};
            request.semanticProvider = this;
            request.kind             = AccessibilityUiActionKind::Invoke;
            return DispatchAccessibilityUiActionToWindowThread(_hwnd, request);
        }
        const auto* record = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& semantic  = record->RichSemantic()->Elements()[_element];
        const bool linkAction = semantic.role == RichText::SemanticRole::Link && ! record->RichSemantic()->IsSourceEditingElement(_element) &&
                                ((! semantic.wiki && semantic.destination.starts_with(L'#')) || record->Text().controlRichText->externalLinkActivationEnabled);
        const bool inlineSource = (semantic.role == RichText::SemanticRole::Link || semantic.role == RichText::SemanticRole::Image) &&
                                  record->RichSemantic()->SourceEditingRange(_element).has_value();
        if (! _codeCopy && ! linkAction && ! record->RichSemantic()->NavigationTarget(_element) &&
            (inlineSource || ! record->RichSemantic()->SourceEditingRange(_element)))
            return UIA_E_NOTSUPPORTED;
        if (! record->controlEnabled)
            return UIA_E_ELEMENTNOTENABLED;
        auto* host   = _target->ResolveHost();
        auto* editor = host ? Detail::RichEditorAccessibilityAccess::As(ResolveIdentifiedControlAtPath(host->GetRoot(), _path, _identity)) : nullptr;
        if (! editor || ! IsControlPathVisible(host->GetRoot(), _path))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! IsControlEffectivelyInteractive(host->GetRoot(), editor))
            return UIA_E_ELEMENTNOTENABLED;
        const auto& document = record->RichSemantic();
        if (_codeCopy)
            return editor->InvokeSemanticCodeCopy(*host, document, _element);
        if (linkAction)
            return editor->NavigateSemanticElement(*host, document, _element) ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
        if (const auto source = document->SourceEditingRange(_element))
        {
            // Publication/binding/epoch guards precede every owner mutation.
            // Neither source inspection nor its reverse action takes OS focus.
            if (editor->GetAcknowledgedSemanticDocument(*host) != document)
                return UIA_E_ELEMENTNOTAVAILABLE;
            return (document->IsSourceEditingElement(_element) ? editor->EndSemanticSourceEdit(*host)
                                                               : editor->BeginSemanticSourceEdit(*host, document, _element))
                       ? S_OK
                       : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
        }
        return editor->NavigateSemanticElement(*host, document, _element) ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    HRESULT STDMETHODCALLTYPE Expand() noexcept override
    {
        const Failure::Scope outerFailureScope;
        return ChangeInlineSource(true);
    }
    HRESULT STDMETHODCALLTYPE Collapse() noexcept override
    {
        const Failure::Scope outerFailureScope;
        return ChangeInlineSource(false);
    }
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& document = *record->RichSemantic();
        const auto role      = document.Elements()[_element].role;
        if (_codeCopy || (role != RichText::SemanticRole::Disclosure &&
                          ((role != RichText::SemanticRole::Link && role != RichText::SemanticRole::Image) || ! document.SourceEditingRange(_element))))
            return UIA_E_NOTSUPPORTED;
        *result = (role == RichText::SemanticRole::Disclosure ? document.Elements()[_element].disclosureExpanded : document.IsSourceEditingElement(_element))
                      ? ExpandCollapseState_Expanded
                      : ExpandCollapseState_Collapsed;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = ToggleState_Off;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& element = record->RichSemantic()->Elements()[_element];
        if (element.role != RichText::SemanticRole::Task)
            return UIA_E_NOTSUPPORTED;
        *result = element.task == RichText::MarkdownTask::Checked ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetItem(int row, int column, IRawElementProviderSimple** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto elements = record->RichSemantic()->Elements();
        if (elements[_element].role != RichText::SemanticRole::Table)
            return UIA_E_NOTSUPPORTED;
        if (row < 0 || column < 0 || static_cast<size_t>(row) >= elements[_element].rows || static_cast<size_t>(column) >= elements[_element].columns)
            return E_INVALIDARG;
        auto index = elements[_element].firstChild;
        while (row-- > 0 && index != RichText::MarkdownNoNode)
            index = elements[index].nextSibling;
        if (index == RichText::MarkdownNoNode)
            return E_UNEXPECTED;
        index = elements[index].firstChild;
        while (column-- > 0 && index != RichText::MarkdownNoNode)
            index = elements[index].nextSibling;
        HRESULT failure{};
        auto cell = Create(_target, _hwnd, *record, index, false, &failure);
        if (! cell)
            return failure;
        *result = cell.detach();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_RowCount(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return TableCount(true, result);
    }
    HRESULT STDMETHODCALLTYPE get_ColumnCount(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return TableCount(false, result);
    }
    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->RichSemantic()->Elements()[_element].role != RichText::SemanticRole::Table)
            return UIA_E_NOTSUPPORTED;
        return SetProviderArray(result, {});
    }
    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return Headers(false, result);
    }
    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = RowOrColumnMajor_RowMajor;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        return record->RichSemantic()->Elements()[_element].role == RichText::SemanticRole::Table ? S_OK : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
    }
    HRESULT STDMETHODCALLTYPE get_Row(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return CellCoordinate(true, result);
    }
    HRESULT STDMETHODCALLTYPE get_Column(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return CellCoordinate(false, result);
    }
    HRESULT STDMETHODCALLTYPE get_RowSpan(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return CellSpan(result);
    }
    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int* result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return CellSpan(result);
    }
    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->RichSemantic()->Elements()[_element].role != RichText::SemanticRole::Cell)
            return UIA_E_NOTSUPPORTED;
        const auto index = TableAncestor(*record);
        if (index == RichText::MarkdownNoNode)
            return UIA_E_NOTSUPPORTED;
        HRESULT failure{};
        auto table = Create(_target, _hwnd, *record, index, false, &failure);
        if (! table)
            return failure;
        *result = table.detach();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->RichSemantic()->Elements()[_element].role != RichText::SemanticRole::Cell)
            return UIA_E_NOTSUPPORTED;
        return SetProviderArray(result, {});
    }
    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY** result) noexcept override
    {
        const Failure::Scope outerFailureScope;
        return Headers(true, result);
    }
    [[nodiscard]] bool Matches(const AccessibilityControlNavigationSnapshot& record) const noexcept
    {
        const auto document = _document.lock();
        return record.HasCurrentRichSemantic() && document && document == record.RichSemantic() && _semanticRevision == record.RichSemanticRevision() &&
               SameControlIdentity(_identity, CaptureControlIdentity(record)) && AreControlPathsEqual(_path, record.path);
    }
    [[nodiscard]] size_t Element() const noexcept
    {
        return _element;
    }

private:
    HRESULT ChangeInlineSource(bool expand) noexcept
    try
    {
        Failure::Scope failureScope;
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (GetCurrentThreadId() != (_target->embedded ? _target->threadId : snapshot->windowThreadId))
        {
            if (_target->embedded)
                return RPC_E_WRONG_THREAD;
            AccessibilityUiActionRequest request{.stringValue = std::wstring(0u, L' '), .textRangeBoundsDip = std::vector<D2D1_RECT_F>(0u)};
            request.semanticProvider = this;
            request.kind             = expand ? AccessibilityUiActionKind::Expand : AccessibilityUiActionKind::Collapse;
            return DispatchAccessibilityUiActionToWindowThread(_hwnd, request);
        }
        const auto* record = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& document = record->RichSemantic();
        const auto role      = document->Elements()[_element].role;
        if (_codeCopy || (role != RichText::SemanticRole::Disclosure &&
                          ((role != RichText::SemanticRole::Link && role != RichText::SemanticRole::Image) || ! document->SourceEditingRange(_element))))
            return UIA_E_NOTSUPPORTED;
        if (! record->controlEnabled)
            return UIA_E_ELEMENTNOTENABLED;
        auto* host   = _target->ResolveHost();
        auto* editor = host ? Detail::RichEditorAccessibilityAccess::As(ResolveIdentifiedControlAtPath(host->GetRoot(), _path, _identity)) : nullptr;
        if (! editor || ! IsControlPathVisible(host->GetRoot(), _path))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! IsControlEffectivelyInteractive(host->GetRoot(), editor))
            return UIA_E_ELEMENTNOTENABLED;
        if (editor->GetAcknowledgedSemanticDocument(*host) != document)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const bool expanded =
            role == RichText::SemanticRole::Disclosure ? document->Elements()[_element].disclosureExpanded : document->IsSourceEditingElement(_element);
        if (expanded == expand)
            return S_OK;
        const wil::com_ptr_nothrow<WindowHostAccessibilityTarget> notificationTarget = _target;
        const auto reservation = BeginRichSemanticStateChange(*notificationTarget.get(),
                                                              *record,
                                                              _element,
                                                              document->Syntax()->Revision(),
                                                              UIA_ExpandCollapseExpandCollapseStatePropertyId,
                                                              expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed,
                                                              expand ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
        if (! reservation)
            return HRESULT_FROM_WIN32(ERROR_BUSY);
        const bool applied = role == RichText::SemanticRole::Disclosure ? editor->SetSemanticDisclosure(*host, document, _element, expand)
                             : expand                                   ? editor->BeginSemanticSourceEdit(*host, document, _element)
                                                                        : editor->EndSemanticSourceEdit(*host);
        CompleteRichSemanticStateChange(*notificationTarget.get(), reservation.value(), applied);
        return applied ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    [[nodiscard]] std::optional<D2D1_RECT_F> CopyBounds(const AccessibilitySnapshot& snapshot,
                                                        const AccessibilityControlNavigationSnapshot& record) const noexcept
    {
        if (_element >= record.Text().controlRichText->copyBounds.size())
            return std::nullopt;
        // W5.3: both rectangles are stored in the editor's own coordinates; resolved to where they are shown.
        const AccessibilityScrollScope* const scope = FindSnapshotControlScope(snapshot, record.path);
        const auto& storedCopy                      = record.Text().controlRichText->copyBounds[_element];
        const auto& storedFrame                     = record.Text().controlRichText->bounds[_element];
        auto bounds                                 = storedCopy ? ResolveInControlScope(scope, *storedCopy) : std::nullopt;
        const auto clip                             = FindSnapshotFragmentBounds(snapshot, AccessibilityFragmentKind::Control, record.path, 0u, 0u, 0u);
        const auto frame                            = storedFrame ? ResolveInControlScope(scope, *storedFrame) : std::nullopt;
        if (! bounds || ! clip || ! frame)
            return std::nullopt;
        bounds->left   = std::max({bounds->left, clip->left, frame->left});
        bounds->top    = std::max({bounds->top, clip->top, frame->top});
        bounds->right  = std::min({bounds->right, clip->right, frame->right});
        bounds->bottom = std::min({bounds->bottom, clip->bottom, frame->bottom});
        return bounds->left < bounds->right && bounds->top < bounds->bottom ? bounds : std::nullopt;
    }
    [[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureSnapshot() const noexcept
    {
        const auto snapshot = GuardedElementSnapshot(_target, _hwnd, {}, &_path, _identity);
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        return record && Matches(*record) && _element < record->Text().controlRichText->bounds.size() &&
                       (! _codeCopy || (_element < record->Text().controlRichText->copyBounds.size() && record->Text().controlRichText->copyBounds[_element]))
                   ? snapshot
                   : nullptr;
    }
    [[nodiscard]] const AccessibilityControlNavigationSnapshot* Record(const std::shared_ptr<const AccessibilitySnapshot>& snapshot) const noexcept
    {
        return snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    }
    [[nodiscard]] size_t TableAncestor(const AccessibilityControlNavigationSnapshot& record) const noexcept
    {
        const auto elements = record.RichSemantic()->Elements();
        for (auto parent = _element; parent != RichText::MarkdownNoNode; parent = elements[parent].parent)
            if (elements[parent].role == RichText::SemanticRole::Table)
                return parent;
        return RichText::MarkdownNoNode;
    }
    HRESULT TableCount(bool rows, int* result) const noexcept
    {
        if (! result)
            return E_POINTER;
        *result             = 0;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& element = record->RichSemantic()->Elements()[_element];
        if (element.role != RichText::SemanticRole::Table)
            return UIA_E_NOTSUPPORTED;
        *result = static_cast<int>(rows ? element.rows : element.columns);
        return S_OK;
    }
    HRESULT CellCoordinate(bool row, int* result) const noexcept
    {
        if (! result)
            return E_POINTER;
        *result             = 0;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto elements = record->RichSemantic()->Elements();
        if (elements[_element].role != RichText::SemanticRole::Cell)
            return UIA_E_NOTSUPPORTED;
        const auto index  = row ? elements[_element].parent : _element;
        const auto parent = elements[index].parent;
        for (auto child = elements[parent].firstChild; child != index && child != RichText::MarkdownNoNode; child = elements[child].nextSibling)
            ++*result;
        return S_OK;
    }
    HRESULT CellSpan(int* result) const noexcept
    {
        int coordinate = 0;
        const auto hr  = CellCoordinate(true, &coordinate);
        if (! result)
            return E_POINTER;
        *result = SUCCEEDED(hr) ? 1 : 0;
        return hr;
    }
    HRESULT Headers(bool forCell, SAFEARRAY** result) noexcept
    {
        if (! result)
            return E_POINTER;
        *result             = nullptr;
        const auto snapshot = CaptureSnapshot();
        const auto* record  = Record(snapshot);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const auto elements = record->RichSemantic()->Elements();
        if (elements[_element].role != (forCell ? RichText::SemanticRole::Cell : RichText::SemanticRole::Table))
            return UIA_E_NOTSUPPORTED;
        const auto table = TableAncestor(*record);
        if (table == RichText::MarkdownNoNode)
            return UIA_E_NOTSUPPORTED;
        const auto row = elements[table].firstChild;
        int column     = 0;
        if (forCell)
        {
            const auto hr = CellCoordinate(false, &column);
            if (FAILED(hr))
                return hr;
        }
        try
        {
            Failure::Scope failureScope;
            std::vector<wil::com_ptr_nothrow<IRawElementProviderSimple>> owners(0u);
            std::vector<IRawElementProviderSimple*> raw(0u);
            int ordinal = 0;
            if (row != RichText::MarkdownNoNode)
                for (auto child = elements[row].firstChild; child != RichText::MarkdownNoNode; child = elements[child].nextSibling, ++ordinal)
                    if (elements[child].tableHeader && (! forCell || ordinal == column))
                    {
                        HRESULT failure{};
                        auto peer = Create(_target, _hwnd, *record, child, false, &failure);
                        if (! peer)
                            return failure;
                        raw.push_back(peer.get());
                        owners.push_back(std::move(peer));
                    }
            return SetProviderArray(result, raw);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    std::atomic<ULONG> _references{1u};
    WindowHostAccessibilityTarget* _target;
    HWND _hwnd;
    ControlPath _path;
    AccessibilityControlIdentity _identity;
    std::weak_ptr<const RichText::SemanticDocument> _document;
    uint64_t _publication, _semanticRevision;
    size_t _element;
    bool _codeCopy{};
};
#pragma warning(pop)
