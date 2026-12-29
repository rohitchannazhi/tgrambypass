var DEFAULT_QUICK_PROMPTS = [
  'Weather today and tomorrow?',
  'Top news headlines right now',
  'Tell me something interesting',
  ''
];

var quickPromptInputs = DEFAULT_QUICK_PROMPTS.map(function(prompt, i) {
  return {
    type: 'input',
    messageKey: 'QuickPrompt' + (i + 1),
    label: 'Quick prompt ' + (i + 1),
    defaultValue: prompt,
    attributes: { maxlength: 60 }
  };
});

module.exports = [
  { type: 'heading', defaultValue: 'Claude' },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Account' },
      {
        type: 'input',
        messageKey: 'ApiKey',
        label: 'Claude API key',
        description: 'Create one at platform.claude.com. It stays on this phone, and usage is billed to your API account.',
        attributes: { type: 'password', placeholder: 'sk-ant-...', autocomplete: 'off', autocapitalize: 'off' }
      },
      {
        type: 'select',
        messageKey: 'Model',
        label: 'Model',
        defaultValue: 'claude-opus-5-6',
        options: [
          { label: 'Opus 5.6 (most capable)', value: 'claude-opus-5-6' },
          { label: 'Sonnet 5.6 (cheaper)', value: 'claude-sonnet-5-6' },
          { label: 'Haiku 5.5 (cheapest)', value: 'claude-haiku-5-5' }
        ]
      },
      {
        type: 'toggle',
        messageKey: 'WebSearch',
        label: 'Search the web when needed',
        description: 'Searches are billed separately from tokens.',
        defaultValue: true
      }
    ]
  },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Asking' },
      {
        type: 'toggle',
        messageKey: 'ConfirmVoice',
        label: 'Review dictation before sending',
        defaultValue: true
      },
      {
        type: 'input',
        messageKey: 'Instructions',
        label: 'About you',
        description: 'Sent with every question. For example, your city and preferred units.'
      }
    ]
  },
  {
    type: 'section',
    items: [
      { type: 'heading', defaultValue: 'Quick prompts' },
      { type: 'text', defaultValue: 'Hold Select on the watch to use these.' }
    ].concat(quickPromptInputs)
  },
  { type: 'submit', defaultValue: 'Save' }
];
module.exports.DEFAULT_QUICK_PROMPTS = DEFAULT_QUICK_PROMPTS;
