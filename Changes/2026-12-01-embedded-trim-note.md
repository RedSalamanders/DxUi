- Document who trims the graphics device of an embedded view: a view makes one surface per pixel size, a driver may
  keep internal buffers for the surfaces it released, and an application that renders views without presenting calls
  `IDXGIDevice3::Trim` on its own device when it goes idle; DxUi never trims a borrowed device. Text of the hosting
  guide and of the embedded rendering contract only: no code, test or gallery change.
