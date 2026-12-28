#ifndef __CSSPARSER_HH__
#define __CSSPARSER_HH__

#include "css.hh"

class DilloHtml;

class CssParser {
   private:
      typedef enum {
         CSS_TK_DECINT, CSS_TK_FLOAT, CSS_TK_COLOR, CSS_TK_SYMBOL,
         CSS_TK_STRING, CSS_TK_CHAR, CSS_TK_END
      } CssTokenType;

      static const int maxStrLen = 256;
      CssContext *context;
      CssOrigin origin;
      const DilloUrl *baseUrl;
      DilloHtml *html; /* page being parsed, for light-dark() and media queries */

      const char *buf;
      int buflen, bufptr;

      CssTokenType ttype;
      char tval[maxStrLen];
      bool withinBlock;
      bool spaceSeparated; /* used when parsing CSS selectors */

      CssParser(CssContext *context, CssOrigin origin, const DilloUrl *baseUrl,
                const char *buf, int buflen, int sheetBase);

      /** Base position in the cascade for the current style sheet; each
       * rule gets sheetBase + ruleIndex. */
      int sheetBase, ruleIndex;
      int getChar();
      void ungetChar();
      void nextToken();
      bool skipString(int c, const char *string);
      bool tokenMatchesProperty(CssPropertyName prop, CssValueType * type);
      bool parseValue(CssPropertyName prop, CssValueType type,
                      CssPropertyValue * val);
      bool parseWeight();
      bool parseRgbColorComponent(int32_t *cc, int *percentage);
      bool parseRgbColor(int32_t *c);
      bool parseColorArg(int32_t *c);
      static int effectiveColorScheme(DilloHtml *html);
      void parseDeclaration(CssPropertyList * props,
                            CssPropertyList * importantProps);
      bool parseSimpleSelector(CssSimpleSelector *selector);
      bool parseAttributeSelector(CssSimpleSelector *selector);
      /* Parse the argument of :is()/:where()/:not(); the current token
       * must be '('. kind: 0=:is, 1=:where, 2=:not. */
      bool parsePseudoClassSelectorList(CssSimpleSelector *selector, int kind);
      char *parseUrl();
      void parseImport(DilloHtml *html);
      void parseMedia(DilloHtml *html);
      bool parseMediaList(DilloHtml *html, bool *selected);
      bool parseMediaQuery(DilloHtml *html, bool *selected);
      bool parseMediaExpression(DilloHtml *html, bool *result);
      bool mediaLengthPx(DilloHtml *html, float value, CssLengthType type,
                         float *px);
      CssSelector *parseSelector();
      void parseRuleset();
      /* Lenient parsing of @layer/@supports: the prelude is skipped and
       * block contents are parsed as normal rules, applying
       * unconditionally (no layer ordering / supports evaluation). */
      void parseLenientBlock(DilloHtml *html);
      void ignoreBlock();
      void ignoreStatement();

   public:
      static void parseDeclarationBlock(const DilloUrl *baseUrl,
                                        const char *buf, int buflen,
                                        CssPropertyList *props,
                                        CssPropertyList *propsImortant);
      /* Re-parse a shorthand declaration with the classic value parsers
       * (skips the raw-value capture, preventing infinite recursion). */
      static void parseShorthandDeclaration(const DilloUrl *baseUrl,
                                            const char *buf, int buflen,
                                            CssPropertyList *props,
                                            CssPropertyList *propsImortant);
      static void parse(DilloHtml *html, const DilloUrl *baseUrl, CssContext *context,
                        const char *buf, int buflen, CssOrigin origin,
                        int sheetOrder = 0);
      static const char *propertyNameString(CssPropertyName name);
};

#endif
