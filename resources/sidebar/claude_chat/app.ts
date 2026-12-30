// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import type {ActivePage, Setup} from '../chat.mojom-webui.js';
import {ApprovalDecision} from '../chat.mojom-webui.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {knownModels} from '../claude_models.js';
import {i18n, i18nF} from '../i18n.js';
import '../compass_icon.js';

import {ClaudeChatBrowserProxy} from './browser_proxy.js';
import type {AssistantTurn, ContentBlock, MemoryView, ToolView, UserTurn} from './conversation.js';
import {Conversation, pageBlock} from './conversation.js';
import './turn.js';

const ASSISTANT_NAMES: Record<string, string> = {
  anthropic: 'Claude',
  openai: 'GPT',
  gemini: 'Gemini',
};

// A message written while Claude was replying, sent when the reply ends.
interface Queued {
  text: string;
  // From the command bar's "Ask Claude": it goes with the page.
  attachPage: boolean;
}

interface Approval {
  id: number;
  title: string;
  detail: string;
  // God mode: "Don't ask again" may answer it.
  canRemember: boolean;
}

// How many rounds of tools a message may take before Claude stops and the
// user is asked to go on.
const MAX_TOOL_ROUNDS = 40;

// A tool result's content as the panel shows it.
interface ToolResultJson {
  content: ContentBlock[];
  is_error: boolean;
  memory?: MemoryView;
  // A Boost tool's change (docs/design/boosts.md).
  boost?: MemoryView;
  // A plugin tool's change (docs/design/claude.md, "Plugins").
  plugin?: MemoryView;
  // set_setting's change (docs/design/claude.md, "God mode").
  setting?: MemoryView;
}

function toolView(result: ToolResultJson): ToolView {
  const text = result.content.filter(b => b.type === 'text')
                   .map(b => b.text || '')
                   .join('\n');
  const image = result.content.find(b => b.type === 'image');
  const source = image?.['source'] as {media_type: string, data: string} |
      undefined;
  return {
    running: false,
    isError: result.is_error,
    text,
    image: source ? `data:${source.media_type};base64,${source.data}` :
                    undefined,
    memory: result.memory ??
        (result.boost ? {...result.boost, boost: true} : undefined) ??
        (result.plugin ? {...result.plugin, plugin: true} : undefined) ??
        (result.setting ? {...result.setting, setting: true} : undefined),
  };
}

// The chat with Claude, in the window's side panel. The page keeps the
// conversation and sends it whole for each reply (the browser adds the key,
// the model and the system prompt); each message can carry the active page's
// text. Enter sends, Shift+Enter is a new line, Esc stops a reply. See
// docs/design/claude.md, "Chat panel".
//
// In Claude Code mode (D8) Claude Code keeps the conversation and runs the
// tools: one Send gets every step of the reply, each starting with its
// message_start, with the tools' results in between (onToolResult_), and
// the page only shows them.
export class CompassClaudeChatAppElement extends CrLitElement {
  static get is() {
    return 'compass-claude-chat-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      approvals_: {type: Array},
      attachPage_: {type: Boolean},
      claudeCode_: {type: Boolean},
      hasKey_: {type: Boolean},
      offInSpace_: {type: Boolean},
      model_: {type: String},
      provider_: {type: String},
      pageReadable_: {type: Boolean},
      pageTitle_: {type: String},
      pageUrl_: {type: String},
      queued_: {type: Array},
      revision_: {type: Number},
      signInNote_: {type: String},
      streaming_: {type: Boolean},
      taskTitle_: {type: String},
      text_: {type: String},
    };
  }

  // What tools ask the user before they act, oldest first; the first one
  // shows (docs/design/claude.md, "Files").
  protected accessor approvals_: Approval[] = [];
  protected accessor attachPage_: boolean = true;
  protected accessor claudeCode_: boolean = false;
  protected accessor hasKey_: boolean = true;
  // AI is off in the space the window shows (docs/design/claude.md, "Per
  // space"): the conversation stays, and nothing more is sent.
  protected accessor offInSpace_: boolean = false;
  protected accessor model_: string = '';
  // How signing in with ChatGPT goes, before the chat is set up.
  protected accessor signInNote_: string = '';
  private signInAttempt_: number = 0;
  // Who answers (ProviderId()): the model menu offers its known models.
  protected accessor provider_: string = 'anthropic';
  protected accessor pageReadable_: boolean = false;
  protected accessor pageTitle_: string = '';
  protected accessor pageUrl_: string = '';
  // Messages waiting for the reply to end, oldest first; the next goes when
  // a task ends without an error (docs/design/claude.md, "Chat panel").
  protected accessor queued_: Queued[] = [];
  // Bumped when the conversation changes, to render it again.
  protected accessor revision_: number = 0;
  // From a message being sent until Claude's last reply to it, tools and
  // all.
  protected accessor streaming_: boolean = false;
  // The tab Claude acts on during the task.
  protected accessor taskTitle_: string = '';
  protected accessor text_: string = '';

  conversation = new Conversation();
  protected suggestions_ = [
    i18n('claudeChatSuggestSummarize'),
    i18n('claudeChatSuggestKeyPoints'),
    i18n('claudeChatSuggestExplain'),
  ];

  private browserProxy_ = ClaudeChatBrowserProxy.getInstance();
  private listenerIds_: number[] = [];
  // The page last attached in this conversation, not sent again unchanged.
  private attachedUrl_ = '';
  // Follow the reply down unless the user scrolled up.
  private stickToBottom_ = true;
  // Bumped by each message and by Stop, so a late tool result from a task
  // that ended is dropped.
  private task_ = 0;
  private toolRounds_ = 0;
  // Claude Code mode after Continue in Chat: the command bar's exchange,
  // which the next message carries (Claude Code didn't see it).
  private carryOver_ = '';

  override connectedCallback() {
    super.connectedCallback();
    // Follows the window's theme, which follows its space.
    ColorChangeUpdater.forDocument().start();
    const router = this.browserProxy_.callbackRouter;
    this.listenerIds_ = [
      router.onStreamEvent.addListener(this.onStreamEvent_.bind(this)),
      router.onStreamDone.addListener(this.onStreamDone_.bind(this)),
      router.onToolResult.addListener(this.onToolResult_.bind(this)),
      router.onSetupChanged.addListener(this.applySetup_.bind(this)),
      router.onActivePageChanged.addListener(this.applyPage_.bind(this)),
      router.onAsk.addListener(this.ask_.bind(this)),
      router.onContinue.addListener(this.continue_.bind(this)),
      router.onApproval.addListener(this.onApproval_.bind(this)),
      router.onApprovalCancelled.addListener(
          this.onApprovalCancelled_.bind(this)),
    ];
    document.addEventListener('keydown', e => {
      if (e.key === 'Escape' && this.streaming_) {
        e.preventDefault();
        this.stop_();
      }
    });
    this.load_();
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    for (const id of this.listenerIds_) {
      this.browserProxy_.callbackRouter.removeListener(id);
    }
    this.listenerIds_ = [];
  }

  override firstUpdated() {
    this.messages_.addEventListener('scroll', () => {
      const m = this.messages_;
      this.stickToBottom_ = m.scrollHeight - m.scrollTop - m.clientHeight < 24;
    });
  }

  private async load_() {
    const handler = this.browserProxy_.handler;
    const [{setup}, {page}] =
        await Promise.all([handler.getSetup(), handler.getActivePage()]);
    this.applySetup_(setup);
    this.applyPage_(page);
    await this.updateComplete;
    handler.showUI();
    this.input_.focus();
    const {text, context, answer} = await handler.takeQuestion();
    if (answer) {
      this.continue_(text, context, answer);
    } else if (text) {
      this.ask_(text);
    }
  }

  // The command bar's "Continue in Chat": a new chat that starts with its
  // question and Claude's answer there (docs/design/ai-sidebar.md, "Ask in
  // the command bar"). Nothing is sent until the user writes.
  private continue_(question: string, context: string, answer: string) {
    this.queued_ = [];
    if (this.streaming_) {
      this.stop_();
    }
    this.conversation.clear();
    this.attachedUrl_ = '';
    this.attachPage_ = true;
    const content: ContentBlock[] = [];
    if (context) {
      content.push({type: 'text', text: context});
    }
    content.push({type: 'text', text: question});
    this.conversation.addUser({role: 'user', text: question, content});
    this.conversation.turns.push({
      role: 'assistant',
      content: [{type: 'text', text: answer}],
      streaming: false,
    });
    // Claude Code keeps its own conversation, which starts with the next
    // message: that message carries the exchange.
    this.carryOver_ = this.claudeCode_ ?
        `Earlier, in the command bar, I asked: ${question}\n` +
            `You answered: ${answer}` :
        '';
    this.stickToBottom_ = true;
    this.changed_();
    this.input_.focus();
  }

  // The command bar's "Ask Claude". While a reply streams, the question is
  // queued.
  private ask_(text: string) {
    if (this.streaming_) {
      this.queue_(text, true);
      return;
    }
    this.attachPage_ = true;
    this.send_(text);
  }

  private get input_(): HTMLTextAreaElement {
    return this.shadowRoot.querySelector<HTMLTextAreaElement>('#input')!;
  }

  private get messages_(): HTMLElement {
    return this.shadowRoot.querySelector<HTMLElement>('#messages')!;
  }

  private applySetup_(setup: Setup) {
    this.hasKey_ = setup.hasKey;
    this.offInSpace_ = setup.offInSpace;
    this.claudeCode_ = setup.claudeCode;
    this.provider_ = setup.provider;
    document.title = this.getAssistantName_();
    this.model_ = setup.model;
  }

  private applyPage_(page: ActivePage) {
    if (page.url !== this.pageUrl_) {
      // Another page: offer it again.
      this.attachPage_ = true;
    }
    this.pageUrl_ = page.url;
    this.pageTitle_ = page.title;
    this.pageReadable_ = page.readable;
  }

  // The model menu: the provider's known models, and the one in use if it's
  // another (typed in settings, or an OpenAI-compatible server's). Names
  // without the assistant's, which is beside them.
  protected getModels_() {
    const models = knownModels(this.provider_).map(
        m => ({id: m.id, name: m.displayName.replace(/^(Claude |GPT-|Gemini )/, '')}));
    if (this.model_ && !models.some(m => m.id === this.model_)) {
      models.push({id: this.model_, name: this.model_});
    }
    return models;
  }

  protected onModelChange_(e: Event) {
    const model = (e.target as HTMLSelectElement).value;
    this.model_ = model;
    this.browserProxy_.handler.setModel(model);
  }

  // Set up, and AI isn't off in this space.
  protected canAsk_(): boolean {
    return this.hasKey_ && !this.offInSpace_;
  }

  protected canSend_(): boolean {
    return this.canAsk_() && !this.streaming_ &&
        (this.text_.trim() !== '' || this.queued_.length > 0);
  }

  // While Claude replies, Enter queues what's in the field.
  protected canQueue_(): boolean {
    return this.canAsk_() && this.streaming_ && this.text_.trim() !== '';
  }

  // Who answers: the panel's title (the desktop's AssistantName()).
  protected getAssistantName_(): string {
    return ASSISTANT_NAMES[this.provider_] || 'AI';
  }

  // The queue's label. It waits for the reply; with none, it waits for the
  // user (the last task failed or there's no key).
  // "Ask Claude…", "Ask GPT…", "Ask Gemini…", or "Ask AI…" for a server
  // with no name of its own (the desktop's AssistantName()).
  protected getPlaceholder_(): string {
    const name = ASSISTANT_NAMES[this.provider_];
    return name ? i18nF('claudeChatPlaceholder', name) :
                  i18n('claudeChatPlaceholderAi');
  }

  protected getQueuedLabel_(): string {
    return this.streaming_ ? i18n('claudeChatQueuedSends') :
                             i18n('claudeChatQueuedPaused');
  }

  // Tool results show in the rows of the reply that asked for them.
  protected getShownTurns_() {
    return this.conversation.turns.filter(
        turn => turn.role !== 'user' || !turn.tools);
  }

  protected hasTurns_(): boolean {
    return this.conversation.turns.length > 0;
  }

  protected getAttachTitle_(): string {
    return this.attachPage_ ? i18n('claudeChatAttachOn') :
                              i18n('claudeChatAttachOff');
  }

  private changed_() {
    this.revision_++;
    this.scrollDown_();
  }

  private async scrollDown_() {
    await this.updateComplete;
    if (this.stickToBottom_) {
      const m = this.messages_;
      m.scrollTop = m.scrollHeight;
    }
  }

  private async send_(text: string) {
    text = text.trim();
    if (!text || this.streaming_ || !this.canAsk_()) {
      return;
    }
    this.streaming_ = true;
    this.task_++;
    this.toolRounds_ = 0;
    this.taskTitle_ = this.pageTitle_ || this.pageUrl_;
    this.text_ = '';
    this.input_.value = '';
    this.resizeInput_();
    // Claude's tools act on this tab until the next message.
    this.browserProxy_.handler.startTask();
    // A reply that failed or stopped with tools open: they get results.
    this.conversation.closeOpenTools('Not run: the reply ended first.');

    const content: ContentBlock[] = [];
    const turn: UserTurn = {role: 'user', text, content};
    // The browser's context (date, permission, tabs) as it is now, kept in
    // this message for good: earlier messages never change, or the API
    // refuses their replies' thinking.
    const {text: context} = await this.browserProxy_.handler.getContext();
    if (context) {
      content.push({type: 'text', text: context});
    }
    if (this.carryOver_) {
      content.push({type: 'text', text: this.carryOver_});
      this.carryOver_ = '';
    }
    if (this.pageReadable_ && this.attachPage_ &&
        this.pageUrl_ !== this.attachedUrl_) {
      const {page, error} =
          await this.browserProxy_.handler.readActivePage();
      if (page) {
        content.push({
          type: 'text',
          text: pageBlock(page.url, page.title, page.text, page.truncated),
        });
        turn.pageTitle = page.title || page.url;
        turn.pageUrl = page.url;
        this.attachedUrl_ = page.url;
      } else if (error) {
        console.warn('Claude: the page wasn\'t attached:', error);
      }
    }
    content.push({type: 'text', text});
    this.conversation.addUser(turn);
    const messages = this.conversation.messages();
    this.conversation.startReply();
    this.stickToBottom_ = true;
    this.changed_();
    this.browserProxy_.handler.send(JSON.stringify(messages));
  }

  private stop_() {
    this.task_++;
    this.browserProxy_.handler.stop();
    this.conversation.finishReply('');
    this.conversation.closeOpenTools('Stopped by the user.');
    this.streaming_ = false;
    this.unqueueAll_();
    this.changed_();
  }

  private queue_(text: string, attachPage = false) {
    text = text.trim();
    if (text) {
      this.queued_ = [...this.queued_, {text, attachPage}];
      this.scrollDown_();
    }
  }

  // Stop: what was queued goes back into the field, before what's there.
  private unqueueAll_() {
    if (!this.queued_.length) {
      return;
    }
    this.setInput_([...this.queued_.map(q => q.text), this.input_.value.trim()]
                       .filter(text => text)
                       .join('\n\n'));
    this.queued_ = [];
  }

  private setInput_(text: string) {
    this.input_.value = text;
    this.onInputInput_();
    this.input_.focus();
  }

  // The field's text, or (empty, between replies) the next queued message.
  private submit_() {
    const text = this.input_.value.trim();
    if (this.streaming_) {
      if (this.canAsk_() && text) {
        this.queue_(text);
        this.setInput_('');
      }
      return;
    }
    if (text) {
      this.send_(text);
    } else {
      this.sendQueued_();
    }
  }

  private sendQueued_() {
    const next = this.queued_[0];
    if (!next || this.streaming_ || !this.canAsk_()) {
      return;
    }
    this.queued_ = this.queued_.slice(1);
    if (next.attachPage) {
      this.attachPage_ = true;
    }
    this.send_(next.text);
  }

  private onStreamEvent_(name: string, data: string) {
    if (this.claudeCode_ && !this.streaming_) {
      // A reply that was stopped.
      return;
    }
    if (this.claudeCode_ && name === 'message_start' &&
        !this.conversation.streamingTurn) {
      // Claude Code's next step, after its tools ran.
      this.conversation.startReply();
    }
    this.conversation.applyEvent(name, data);
    const turn = this.conversation.streamingTurn;
    if (this.claudeCode_ && name === 'message_stop' &&
        turn?.stopReason === 'tool_use') {
      // Claude Code runs them now; their results come next.
      this.conversation.finishReply('');
      for (const use of turn.content) {
        if (use.type === 'tool_use' && use.id) {
          this.conversation.setTool(use.id, {running: true});
        }
      }
    }
    this.changed_();
  }

  // Claude Code mode: a tool of the reply ran.
  private onToolResult_(toolUseId: string, resultJson: string) {
    if (!this.streaming_) {
      return;
    }
    let result: ToolResultJson;
    try {
      result = JSON.parse(resultJson);
    } catch {
      result = {
        content: [{type: 'text', text: 'The tool failed.'}],
        is_error: true,
      };
    }
    this.conversation.setTool(toolUseId, toolView(result));
    const block: ContentBlock = {
      type: 'tool_result',
      tool_use_id: toolUseId,
      content: result.content,
      is_error: result.is_error,
    };
    const last = this.conversation.turns[this.conversation.turns.length - 1];
    if (last?.role === 'user' && last.tools) {
      last.content.push(block);
    } else {
      this.conversation.addToolResults([block]);
    }
    this.changed_();
  }

  private onStreamDone_(error: string) {
    if (this.claudeCode_) {
      if (!this.streaming_) {
        return;
      }
      if (error && !this.conversation.streamingTurn) {
        // It failed between steps: the error needs a reply to show in.
        this.conversation.startReply();
      }
      this.conversation.finishReply(error);
      this.conversation.closeOpenTools('Not run: the reply ended first.');
      this.endTask_();
      return;
    }
    const turn = this.conversation.streamingTurn;
    this.conversation.finishReply(error);
    if (!error && turn?.stopReason === 'tool_use' && this.streaming_) {
      this.changed_();
      this.runTools_(turn);
      return;
    }
    this.endTask_();
  }

  private endTask_() {
    this.streaming_ = false;
    this.changed_();
    this.input_.focus();
    // The queue goes on, unless the task failed: then it waits for the user
    // (Retry, or Send).
    const last = this.conversation.turns[this.conversation.turns.length - 1];
    if (last?.role !== 'assistant' || !last.error) {
      this.sendQueued_();
    }
  }

  // Runs the reply's tool calls one after the other, then asks for the next
  // reply with their results. The browser checks what each tool may do.
  private async runTools_(turn: AssistantTurn) {
    const task = this.task_;
    if (++this.toolRounds_ > MAX_TOOL_ROUNDS) {
      this.conversation.closeOpenTools(
          'Not run: Claude used many steps; the user may ask to go on.');
      turn.error = i18nF('claudeChatTooManySteps', MAX_TOOL_ROUNDS);
      this.endTask_();
      return;
    }
    const results: ContentBlock[] = [];
    for (const use of turn.content) {
      if (use.type !== 'tool_use' || !use.id) {
        continue;
      }
      this.conversation.setTool(use.id, {running: true});
      this.changed_();
      const {resultJson} = await this.browserProxy_.handler.runTool(
          use.name || '', JSON.stringify(use.input || {}));
      if (task !== this.task_) {
        // Stopped, or another message: its results are closed already.
        return;
      }
      let result: ToolResultJson;
      try {
        result = JSON.parse(resultJson);
      } catch {
        result = {
          content: [{type: 'text', text: 'The tool failed.'}],
          is_error: true,
        };
      }
      this.conversation.setTool(use.id, toolView(result));
      results.push({
        type: 'tool_result',
        tool_use_id: use.id,
        content: result.content,
        is_error: result.is_error,
      });
      this.changed_();
    }
    this.conversation.addToolResults(results);
    const messages = this.conversation.messages();
    this.conversation.startReply();
    this.changed_();
    this.browserProxy_.handler.send(JSON.stringify(messages));
  }

  private resizeInput_() {
    const input = this.input_;
    input.style.height = 'auto';
    input.style.height = `${Math.min(input.scrollHeight, 160)}px`;
  }

  protected onInputInput_() {
    this.text_ = this.input_.value;
    this.resizeInput_();
  }

  protected onInputKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && !e.shiftKey && !e.isComposing) {
      e.preventDefault();
      this.submit_();
    }
  }

  protected onSendClick_() {
    this.submit_();
  }

  protected onQueueClick_() {
    this.submit_();
  }

  // A queued message's text: back into the field, to change it.
  protected onQueuedEditClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    const item = this.queued_[index];
    if (!item) {
      return;
    }
    this.queued_ = this.queued_.filter((_, i) => i !== index);
    this.setInput_([item.text, this.input_.value.trim()]
                       .filter(text => text)
                       .join('\n\n'));
  }

  protected onQueuedRemoveClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    this.queued_ = this.queued_.filter((_, i) => i !== index);
    this.input_.focus();
  }

  protected onStopClick_() {
    this.stop_();
  }

  protected onSuggestionClick_(e: Event) {
    const text = (e.currentTarget as HTMLElement).dataset['text'] || '';
    this.attachPage_ = true;
    this.send_(text);
  }

  protected onAttachClick_() {
    this.attachPage_ = !this.attachPage_;
  }

  // A memory chip's Undo: the browser puts the memory back as it was. A
  // Boost's chip, likewise for the Boost.
  protected async onTurnUndoMemory_(e: CustomEvent<string>) {
    const view = this.conversation.tools.get(e.detail);
    const undo = view?.memory?.undo;
    if (!view?.memory || undo === undefined || view.memory.undone) {
      return;
    }
    const {undone} = view.memory.boost ?
        await this.browserProxy_.handler.undoBoost(undo) :
        view.memory.plugin ?
        await this.browserProxy_.handler.undoPlugin(undo) :
        view.memory.setting ?
        await this.browserProxy_.handler.undoSetting(undo) :
        await this.browserProxy_.handler.undoMemory(undo);
    if (undone) {
      view.memory.undone = true;
      this.changed_();
    }
  }

  protected onTurnRetry_() {
    // The failed exchange goes; its message is sent again.
    const turns = this.conversation.turns;
    const failed = turns.pop();
    const asked = turns.pop();
    if (failed?.role !== 'assistant' || asked?.role !== 'user') {
      return;
    }
    if (asked.tools) {
      // A reply to tool results failed: ask for it again.
      turns.push(asked);
      this.streaming_ = true;
      this.task_++;
      const messages = this.conversation.messages();
      this.conversation.startReply();
      this.changed_();
      this.browserProxy_.handler.send(JSON.stringify(messages));
      return;
    }
    if (asked.pageUrl === this.attachedUrl_) {
      this.attachedUrl_ = '';
    }
    this.changed_();
    this.send_(asked.text);
  }

  protected onNewChatClick_() {
    this.queued_ = [];
    if (this.streaming_) {
      this.stop_();
    }
    this.carryOver_ = '';
    this.conversation.clear();
    this.attachedUrl_ = '';
    this.attachPage_ = true;
    this.changed_();
    this.input_.focus();
  }

  private onApproval_(
      id: number, title: string, detail: string, canRemember: boolean) {
    this.approvals_ = [...this.approvals_, {id, title, detail, canRemember}];
  }

  private onApprovalCancelled_(id: number) {
    this.approvals_ = this.approvals_.filter(approval => approval.id !== id);
  }

  private answer_(decision: ApprovalDecision) {
    const approval = this.approvals_[0];
    if (!approval) {
      return;
    }
    this.approvals_ = this.approvals_.slice(1);
    this.browserProxy_.handler.answerApproval(approval.id, decision);
  }

  protected onAllowClick_() {
    this.answer_(ApprovalDecision.kAllow);
  }

  protected onAllowForChatClick_() {
    this.answer_(ApprovalDecision.kAllowForChat);
  }

  protected onDontAskAgainClick_() {
    this.answer_(ApprovalDecision.kDontAskAgain);
  }

  protected onDenyClick_() {
    this.answer_(ApprovalDecision.kDeny);
  }

  protected onCloseClick_() {
    this.browserProxy_.handler.closePanel();
  }

  protected onOpenSettingsClick_() {
    this.browserProxy_.handler.openSettings();
  }

  // Again while one is underway (its tab was closed) starts over.
  protected async onChatGptClick_() {
    const attempt = ++this.signInAttempt_;
    this.signInNote_ = i18n('claudeChatFinishSignIn');
    const {error} = await this.browserProxy_.handler.signInWithChatGPT();
    if (attempt === this.signInAttempt_) {
      this.signInNote_ = error;
    }
  }

  // Links in replies open in a tab, not in the panel.
  protected onMessagesClick_(e: MouseEvent) {
    // The link is inside a turn's shadow tree.
    const link = e.composedPath().find(
        (node): node is HTMLAnchorElement => node instanceof HTMLAnchorElement);
    if (link) {
      e.preventDefault();
      this.browserProxy_.handler.openLink(link.href);
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-claude-chat-app': CompassClaudeChatAppElement;
  }
}

customElements.define(
    CompassClaudeChatAppElement.is, CompassClaudeChatAppElement);
